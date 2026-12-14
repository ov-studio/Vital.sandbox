/*----------------------------------------------------------------
     Resource: Vital.sandbox
     Script: API: utility: easing.h
     Author: ov-studio
     Developer(s): Aviril, Tron, Mario, Аниса, A-Variakojiene
     DOC: 14/09/2022
     Desc: Easing APIs
----------------------------------------------------------------*/


//////////////
// Imports //
//////////////

#pragma once
#include <Vital.sandbox/Manager/public/sandbox.h>


/////////////////////////
// Vital: API: Easing //
/////////////////////////

namespace Vital::Sandbox::API {
    struct Easing : vm_module {
        inline static const std::vector<std::string> base_scope = {"util", "easing"};

        // Helpers //
        static void bind_curve(Machine* vm, const std::string& name, double (*curve)(double)) {
            API::bind(vm, base_scope, name, [curve](auto vm, auto& id) -> int {
                vm_args(vm, id, "(progress)")
                    .require(1, &Machine::is_number);

                vm -> push_value(curve(vm -> get_double(1)));
                return 1;
            });
        }

        static void bind_back(Machine* vm, const std::string& name, double (*curve)(double, double)) {
            const std::string usage = fmt::format("(progress, overshoot = {})", Tool::Easing::BACK_OVERSHOOT);
            API::bind(vm, base_scope, name, [curve, usage](auto vm, auto& id) -> int {
                vm_args(vm, id, usage)
                    .require(1, &Machine::is_number)
                    .optional(2, &Machine::is_number);

                auto progress = vm -> get_double(1);
                auto overshoot = vm -> is_number(2) ? vm -> get_double(2) : Tool::Easing::BACK_OVERSHOOT;
                vm -> push_value(curve(progress, overshoot));
                return 1;
            });
        }

        static void bind_elastic(Machine* vm, const std::string& name, double (*curve)(double, double, double), double default_period) {
            const std::string usage = fmt::format("(progress, amplitude = {:.1f}, period = {})", Tool::Easing::ELASTIC_AMPLITUDE, default_period);
            API::bind(vm, base_scope, name, [curve, usage, default_period](auto vm, auto& id) -> int {
                vm_args(vm, id, usage)
                    .require(1, &Machine::is_number)
                    .optional(2, &Machine::is_number)
                    .optional(3, &Machine::is_number);

                auto progress = vm -> get_double(1);
                auto amplitude = vm -> is_number(2) ? vm -> get_double(2) : Tool::Easing::ELASTIC_AMPLITUDE;
                auto period = vm -> is_number(3) ? vm -> get_double(3) : default_period;
                vm -> push_value(curve(progress, amplitude, period));
                return 1;
            });
        }


        // Binders //
        static void bind(Machine* vm) {
            API::bind(vm, base_scope, "lerp", [](auto vm, auto& id) -> int {
                vm_args(vm, id, "(from, to, progress)")
                    .require(1, &Machine::is_number)
                    .require(2, &Machine::is_number)
                    .require(3, &Machine::is_number);

                auto from = vm -> get_double(1);
                auto to = vm -> get_double(2);
                auto progress = vm -> get_double(3);
                vm -> push_value(from + (to - from)*progress);
                return 1;
            });

            bind_curve(vm, "linear",        &Tool::Easing::linear);
            bind_curve(vm, "sine_in",       &Tool::Easing::Sine::in);
            bind_curve(vm, "sine_out",      &Tool::Easing::Sine::out);
            bind_curve(vm, "sine_in_out",   &Tool::Easing::Sine::in_out);
            bind_curve(vm, "quad_in",       &Tool::Easing::Quad::in);
            bind_curve(vm, "quad_out",      &Tool::Easing::Quad::out);
            bind_curve(vm, "quad_in_out",   &Tool::Easing::Quad::in_out);
            bind_curve(vm, "cubic_in",      &Tool::Easing::Cubic::in);
            bind_curve(vm, "cubic_out",     &Tool::Easing::Cubic::out);
            bind_curve(vm, "cubic_in_out",  &Tool::Easing::Cubic::in_out);
            bind_curve(vm, "quart_in",      &Tool::Easing::Quart::in);
            bind_curve(vm, "quart_out",     &Tool::Easing::Quart::out);
            bind_curve(vm, "quart_in_out",  &Tool::Easing::Quart::in_out);
            bind_curve(vm, "quint_in",      &Tool::Easing::Quint::in);
            bind_curve(vm, "quint_out",     &Tool::Easing::Quint::out);
            bind_curve(vm, "quint_in_out",  &Tool::Easing::Quint::in_out);
            bind_curve(vm, "expo_in",       &Tool::Easing::Expo::in);
            bind_curve(vm, "expo_out",      &Tool::Easing::Expo::out);
            bind_curve(vm, "expo_in_out",   &Tool::Easing::Expo::in_out);
            bind_curve(vm, "circ_in",       &Tool::Easing::Circ::in);
            bind_curve(vm, "circ_out",      &Tool::Easing::Circ::out);
            bind_curve(vm, "circ_in_out",   &Tool::Easing::Circ::in_out);
            bind_curve(vm, "bounce_in",     &Tool::Easing::Bounce::in);
            bind_curve(vm, "bounce_out",    &Tool::Easing::Bounce::out);
            bind_curve(vm, "bounce_in_out", &Tool::Easing::Bounce::in_out);

            bind_back(vm, "back_in",       &Tool::Easing::Back::in);
            bind_back(vm, "back_out",      &Tool::Easing::Back::out);
            bind_back(vm, "back_in_out",   &Tool::Easing::Back::in_out);

            bind_elastic(vm, "elastic_in",    &Tool::Easing::Elastic::in, Tool::Easing::ELASTIC_PERIOD);
            bind_elastic(vm, "elastic_out",   &Tool::Easing::Elastic::out, Tool::Easing::ELASTIC_PERIOD);
            bind_elastic(vm, "elastic_in_out",&Tool::Easing::Elastic::in_out, Tool::Easing::ELASTIC_PERIOD_IN_OUT);
        }
    };
}