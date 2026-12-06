// Thread-safe console output.
//
// The receiving and maintenance threads print events while the user is typing.
// event() prints the message on a new line and then shows the "You: " prompt
// again, so the user knows where to continue typing.

#pragma once

#include <string>

namespace p2p {

class Console {
public:
    // Print one line (adds the newline)
    static void line(const std::string& text);

    // Print a background event: "\n<text>\nYou: "
    static void event(const std::string& text);

    // Show the "You: " prompt
    static void prompt();
};

}  // namespace p2p
