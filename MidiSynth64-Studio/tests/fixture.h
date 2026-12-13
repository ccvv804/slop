#pragma once
#include "session.h"

// CTest runs in the build tree. No test resources are linked into the GUI.
struct TestSession : Session {
    TestSession() {
        Sf2Bank font;
        font.LoadFile(L"fixtures/MiniKeys.sf2");
        SetBank(std::move(font), L"fixtures/MiniKeys.sf2");
        if (!player.LoadFile(L"fixtures/Afterglow.mid"))
            throw std::runtime_error("missing test sequence");
    }
    bool GsDemo() { return player.LoadFile(L"fixtures/Two Maps.mid"); }
    bool InsertDemo() { return player.LoadFile(L"fixtures/Insert 64.mid"); }
    bool PolyDemo() { return player.LoadFile(L"fixtures/Pedal Lights.mid"); }
};
