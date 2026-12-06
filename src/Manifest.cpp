#include "Manifest.h"

extern "C"
{
#include "monocypher-ed25519.h"
}

#include <array>

namespace DillonBastanUpdater
{
namespace
{
constexpr std::array<uint8_t, 32> publicKey{
    0xcd, 0xc5, 0xdb, 0xd4, 0x2f, 0xd5, 0x09, 0x3b, 0xc9, 0x73, 0x25, 0x6c, 0x17, 0x76, 0x34, 0xf9,
    0x04, 0x0e, 0x39, 0x13, 0x71, 0xf9, 0x08, 0x72, 0x65, 0x6b, 0x4e, 0xc1, 0xeb, 0x77, 0x89, 0xaa};

juce::String platformKey()
{
#if JUCE_MAC
	return "macos-universal";
#elif JUCE_WINDOWS
	return "windows-x64";
#elif JUCE_LINUX && JUCE_64BIT
	return "linux-x64";
#else
	return {};
#endif
}

bool validVersion(const juce::String& version)
{
	return version.isNotEmpty() && version.length() <= 64 &&
	       version.containsOnly(
	           "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz.-+");
}

bool validHash(const juce::String& hash)
{
	return hash.length() == 64 && hash.containsOnly("0123456789abcdefABCDEF");
}
}  // namespace

juce::Result verifyManifest(const juce::String& envelope, const Product& product,
	                        Manifest& result)
{
	if (envelope.isEmpty() || envelope.getNumBytesAsUTF8() > 256 * 1024)
		return juce::Result::fail("Invalid manifest.");
	const auto root = juce::JSON::parse(envelope);
	const auto* object = root.getDynamicObject();
	if (object == nullptr) return juce::Result::fail("Invalid manifest.");

	const auto payloadText = object->getProperty("payload").toString();
	const auto signatureText = object->getProperty("signature").toString().trim();
	juce::MemoryOutputStream signatureOutput(64);
	if (payloadText.isEmpty() ||
	    !juce::Base64::convertFromBase64(signatureOutput, signatureText) ||
	    signatureOutput.getDataSize() != 64)
		return juce::Result::fail("Invalid manifest signature.");
	const auto signature = signatureOutput.getMemoryBlock();
	if (crypto_ed25519_check(static_cast<const uint8_t*>(signature.getData()), publicKey.data(),
	                         reinterpret_cast<const uint8_t*>(payloadText.toRawUTF8()),
	                         (size_t)payloadText.getNumBytesAsUTF8()) != 0)
		return juce::Result::fail("Invalid manifest signature.");

	const auto payload = juce::JSON::parse(payloadText);
	const auto* payloadObject = payload.getDynamicObject();
	if (payloadObject == nullptr || (int)payloadObject->getProperty("schema") != 1)
		return juce::Result::fail("Unsupported manifest.");

	Manifest parsed;
	parsed.product = payloadObject->getProperty("product").toString();
	parsed.version = payloadObject->getProperty("version").toString().trim();
	parsed.envelope = envelope;
	if (parsed.product != product.id || !validVersion(parsed.version))
		return juce::Result::fail("Invalid product or version.");

	const auto* assets = payloadObject->getProperty("assets").getDynamicObject();
	const auto* asset = assets == nullptr
	                        ? nullptr
	                        : assets->getProperty(platformKey()).getDynamicObject();
	if (asset == nullptr) return juce::Result::fail("No update for this platform.");
	parsed.asset.url = asset->getProperty("url").toString();
	parsed.asset.sha256 = asset->getProperty("sha256").toString().toLowerCase();
	parsed.asset.type = asset->getProperty("installerType").toString();
	parsed.asset.size = (juce::int64)asset->getProperty("bytes");
	const juce::URL url(parsed.asset.url);
	if (!url.isWellFormed() || url.getScheme() != "https" ||
	    !parsed.asset.url.startsWith(product.releasePrefix) || !validHash(parsed.asset.sha256) ||
	    parsed.asset.size <= 0 || parsed.asset.size > 2ll * 1024ll * 1024ll * 1024ll)
		return juce::Result::fail("Invalid update asset.");
#if JUCE_MAC
	if (parsed.asset.type != "pkg") return juce::Result::fail("Invalid update type.");
#elif JUCE_WINDOWS
	if (parsed.asset.type != "nsis") return juce::Result::fail("Invalid update type.");
#else
	if (parsed.asset.type != "tgz") return juce::Result::fail("Invalid update type.");
#endif
	result = std::move(parsed);
	return juce::Result::ok();
}

juce::Result readJob(const juce::File& file, Job& result, bool verifyFile)
{
	if (!file.existsAsFile() || file.isSymbolicLink() || file.getSize() > 512 * 1024)
		return juce::Result::fail("Invalid update job.");
	const auto root = juce::JSON::parse(file.loadFileAsString());
	const auto* object = root.getDynamicObject();
	if (object == nullptr || (int)object->getProperty("schema") != 1)
		return juce::Result::fail("Invalid update job.");
	const auto productID = object->getProperty("product").toString();
	const auto* product = findProduct(productID);
	if (product == nullptr) return juce::Result::fail("Unknown product.");
	Job parsed;
	if (const auto verified = verifyManifest(object->getProperty("manifest").toString(), *product,
	                                         parsed.manifest);
	    verified.failed())
		return verified;
	parsed.installer = juce::File(object->getProperty("installer").toString());
	parsed.source = file;
	if (!parsed.installer.existsAsFile() || parsed.installer.isSymbolicLink() ||
	    parsed.installer.getSize() != parsed.manifest.asset.size)
		return juce::Result::fail("Invalid installer path.");
	if (verifyFile)
		if (const auto verified = verifyInstaller(parsed.installer, parsed.manifest.asset);
		    verified.failed())
			return verified;
	result = std::move(parsed);
	return juce::Result::ok();
}

juce::Result verifyInstaller(const juce::File& file, const Asset& asset)
{
	if (!file.existsAsFile() || file.isSymbolicLink() || file.getSize() != asset.size)
		return juce::Result::fail("Invalid installer.");
	if (juce::SHA256(file).toHexString().toLowerCase() != asset.sha256)
		return juce::Result::fail("Installer verification failed.");
	return juce::Result::ok();
}
}  // namespace DillonBastanUpdater
