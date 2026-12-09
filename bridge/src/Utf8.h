#pragma once

// UTF-8 <-> System::String conversion. Compiled with /clr.
//
// msclr::interop::marshal_as<std::string> uses the ANSI code page, which would break
// umlauts and every non-ASCII character in JSON. These helpers always use UTF-8.

#include <string>

namespace AssistantBridge {

inline std::string ToUtf8(System::String^ s)
{
    if (s == nullptr || s->Length == 0)
    {
        return std::string();
    }
    array<System::Byte>^ bytes = System::Text::Encoding::UTF8->GetBytes(s);
    pin_ptr<System::Byte> pinned = &bytes[0];
    const unsigned char* raw = pinned;
    return std::string(reinterpret_cast<const char*>(raw), static_cast<std::size_t>(bytes->Length));
}

inline System::String^ FromUtf8(const std::string& s)
{
    if (s.empty())
    {
        return System::String::Empty;
    }
    // String(SByte*, int, int, Encoding): MSVC maps SByte* to char* (char is signed there).
    return gcnew System::String(const_cast<char*>(s.data()), 0, static_cast<int>(s.size()),
                                System::Text::Encoding::UTF8);
}

inline System::String^ FromUtf8(const char* s)
{
    return s == nullptr ? System::String::Empty : FromUtf8(std::string(s));
}

}  // namespace AssistantBridge
