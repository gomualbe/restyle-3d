#pragma once

namespace fab {

// Called by the vectored fault handler on the faulting thread after it printed the message.
// If a stop target is armed on this thread, invokes the hook and longjmps to the armed setjmp
// (never returns). Returns only when nothing is armed, so the caller exits the process.
void stop_from_exception(int exit_code, const char* msg);

}  // namespace fab
