#pragma once
#include "Option.h"

namespace SDK {

    class Options : std::enable_shared_from_this<Options> {
    public:
        void setPlayerViewPerspective(int perspective);

        int getPlayerViewPerspective();

        bool getVsync() {
            auto it = std::find_if(options.begin(), options.end(), [](std::unique_ptr<Option>& option) {
                if (option && option->impl->id == OptionID::Vsync) {
                    return true;
                }
            });

            if (it == options.end()) {
                return false;
            }

            return static_cast<BoolOption*>(it->get())->value;
        }

        bool getScreenAnimations() {
            auto* option = findBoolOption(OptionID::ScreenAnimations);
            return option ? option->value : true;
        }

        bool setScreenAnimations(bool value) {
            auto* option = findBoolOption(OptionID::ScreenAnimations);
            if (!option) return false;
            option->value = value;
            return true;
        }

    private:
        BoolOption* findBoolOption(OptionID id) {
            auto it = std::find_if(options.begin(), options.end(), [id](std::unique_ptr<Option>& option) {
                return option && option->impl && option->impl->id == id;
            });
            return it == options.end() ? nullptr : static_cast<BoolOption*>(it->get());
        }

        void* unknown;
        std::array<std::unique_ptr<class Option>, 825> options;

        virtual ~Options() = 0;
    };
}
