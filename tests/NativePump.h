#pragma once

// JUCE の非同期の呼び出し（callAsync、TextEditor の Enter など）は Windows のメッセージで届く。
// テストには JUCE のメッセージの輪がないので、自分で回す
#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>

namespace madizer::test
{
inline void pumpMessages(int rounds = 20)
{
    for (int i = 0; i < rounds; ++i)
    {
        MSG msg;
        while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }
        Sleep(5);
    }
}
} // namespace madizer::test
#endif
