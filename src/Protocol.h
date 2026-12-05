#pragma once

#include <juce_core/juce_core.h>

namespace DillonBastanUpdater
{
enum class Command : uint8_t
{
	registerHost = 1,
	submit = 2,
	status = 3
};

struct Request
{
	Command command{Command::status};
	juce::String product;
	juce::String path;
};

struct Response
{
	bool ok{false};
	int state{0};
	juce::String version;
	juce::String message;
};

juce::MemoryBlock encode(const Request& request);
juce::MemoryBlock encode(const Response& response);
bool decode(const void* data, size_t size, Request& request);
bool decode(const void* data, size_t size, Response& response);
}  // namespace DillonBastanUpdater
