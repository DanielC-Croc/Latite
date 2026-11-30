#pragma once
namespace SDK {
    class ScreenView {
    public:
        // The controller is held in a std::shared_ptr, so the stored object
        // pointer sits at 0x40 and the control block at 0x48. 0x38 is
        // mPointerButtonIds (two ints), which reads as a bogus pointer.
        CLASS_FIELD(class ScreenController*, screenController, 0x40);
        CLASS_FIELD(class VisualTree*, visualTree, 0x50);
    }; // Size: 0x0080
}
