#include "Protocol.h"

#include "Products.h"

namespace DillonBastanUpdater
{
namespace
{
constexpr uint32_t magic = 0x44554231;
constexpr size_t maxMessageSize = 512 * 1024;

template <typename Value>
juce::MemoryBlock write(const Value& value)
{
	juce::MemoryOutputStream output;
	output.writeIntBigEndian((int)magic);
	output.writeIntBigEndian(1);
	value(output);
	return output.getMemoryBlock();
}

bool readHeader(juce::MemoryInputStream& input)
{
	return (uint32_t)input.readIntBigEndian() == magic && input.readIntBigEndian() == 1;
}

bool validString(const juce::String& value, int maxBytes)
{
	return value.getNumBytesAsUTF8() <= maxBytes && !value.containsChar(juce::juce_wchar(0));
}
}  // namespace

juce::MemoryBlock encode(const Request& request)
{
	if (!validString(request.product, 64) || !validString(request.path, 4096)) return {};
	return write(
	    [&](juce::MemoryOutputStream& output)
	    {
		    output.writeByte((char)request.command);
		    output.writeString(request.product);
		    output.writeString(request.path);
	    });
}

juce::MemoryBlock encode(const Response& response)
{
	if (!validString(response.version, 64) || !validString(response.message, 512)) return {};
	return write(
	    [&](juce::MemoryOutputStream& output)
	    {
		    output.writeBool(response.ok);
		    output.writeIntBigEndian(response.state);
		    output.writeString(response.version);
		    output.writeString(response.message);
	    });
}

bool decode(const void* data, size_t size, Request& request)
{
	if (data == nullptr || size < 10 || size > maxMessageSize) return false;
	juce::MemoryInputStream input(data, size, false);
	if (!readHeader(input)) return false;
	const int command = input.readByte();
	if (command < (int)Command::registerHost || command > (int)Command::status) return false;
	Request parsed;
	parsed.command = (Command)command;
	parsed.product = input.readString();
	parsed.path = input.readString();
	if (input.getPosition() != input.getTotalLength() || !validString(parsed.product, 64) ||
	    !validString(parsed.path, 4096) || findProduct(parsed.product) == nullptr)
		return false;
	request = std::move(parsed);
	return true;
}

bool decode(const void* data, size_t size, Response& response)
{
	if (data == nullptr || size < 13 || size > maxMessageSize) return false;
	juce::MemoryInputStream input(data, size, false);
	if (!readHeader(input)) return false;
	Response parsed;
	parsed.ok = input.readBool();
	parsed.state = input.readIntBigEndian();
	parsed.version = input.readString();
	parsed.message = input.readString();
	if (input.getPosition() != input.getTotalLength() || parsed.state < 0 || parsed.state > 6 ||
	    !validString(parsed.version, 64) || !validString(parsed.message, 512))
		return false;
	response = std::move(parsed);
	return true;
}
}  // namespace DillonBastanUpdater
