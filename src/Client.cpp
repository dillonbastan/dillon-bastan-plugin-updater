#include "DillonBastanUpdater/Client.h"

#include "Products.h"
#include "Protocol.h"
#include "Transport.h"

namespace DillonBastanUpdater
{
struct Client::Impl
{
	explicit Impl(juce::String value) : product(std::move(value)) {}

	Response send(Command command, const juce::String& path = {})
	{
		Response response;
		if (findProduct(product) == nullptr) return response;
		const auto bytes = encode(Request{command, product, path});
		juce::MemoryBlock reply;
		if (bytes.isEmpty() || !transact(bytes, reply)) return response;
		decode(reply.getData(), reply.getSize(), response);
		return response;
	}

	juce::String product;
};

Client::Client(juce::String product) : m_impl(std::make_unique<Impl>(std::move(product))) {}
Client::~Client() = default;

bool Client::registerHost()
{
	return m_impl->send(Command::registerHost).ok;
}

bool Client::submit(const juce::File& job)
{
	return job.existsAsFile() && m_impl->send(Command::submit, job.getFullPathName()).ok;
}

Status Client::getStatus()
{
	const auto response = m_impl->send(Command::status);
	return {response.ok ? (JobState)response.state : JobState::unavailable, response.version,
	        response.message};
}

bool Client::isAvailable()
{
	return m_impl->send(Command::status).ok;
}

bool Client::requestEnable()
{
	return enableService();
}
}  // namespace DillonBastanUpdater
