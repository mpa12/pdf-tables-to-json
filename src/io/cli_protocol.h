#pragma once

namespace parsing::cli {
// Returns -1 for positional invocations; otherwise emits the sole protocol response.
int handle_request(int argc, char** argv, const char* operation);
} // namespace parsing::cli
