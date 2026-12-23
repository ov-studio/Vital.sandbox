/*----------------------------------------------------------------
     Resource: Vital.sandbox
     Script: Tool: stack.h
     Author: ov-studio
     Developer(s): Aviril, Tron, Mario, Аниса, A-Variakojiene
     DOC: 14/09/2022
     Desc: Stack Tools
----------------------------------------------------------------*/


//////////////
// Imports //
//////////////

#pragma once
#include <Vital.sandbox/Tool/log.h>


/////////////////////////
// Vital: Tool: Stack //
/////////////////////////

namespace Vital::Tool {
    inline constexpr int stack_max_depth = 64; // Maximum nesting depth when converting untrusted Variants - deeper values are truncated to nil

    struct Stack;
    struct Stack_Value {
        using stack_value = std::variant<
            std::nullptr_t,
            bool,
            int32_t,
            int64_t,
            float,
            double,
            std::string,
            void*,
            std::shared_ptr<void>,
            std::shared_ptr<Stack>
        >;
        stack_value value { nullptr };
        const std::type_info* ptr_type = nullptr;


        // Constructors //
        Stack_Value() = default;
        Stack_Value(std::nullptr_t)                : value(nullptr) {}
        Stack_Value(bool v)                        : value(v) {}
        Stack_Value(int32_t v)                     : value(v) {}
        Stack_Value(int64_t v)                     : value(v) {}
        Stack_Value(float v)                       : value(v) {}
        Stack_Value(double v)                      : value(v) {}
        Stack_Value(const char* v)                 : value(std::string(v)) {}
        Stack_Value(std::string v)                 : value(std::move(v)) {}
        Stack_Value(std::shared_ptr<Stack> v)      : value(std::move(v)) {}
        template<typename T>
        explicit Stack_Value(std::shared_ptr<T> v) : value(std::static_pointer_cast<void>(std::move(v))), ptr_type(&typeid(T)) {}
        template<typename T>
        Stack_Value(T* v)                          : value(static_cast<void*>(v)), ptr_type(&typeid(T)) {}
        template<typename T = void>
        explicit Stack_Value(Stack v) : value(std::make_shared<Stack>(std::move(v))) {}


        // Checkers //
        template<typename T>
        bool is() const { 
            return std::holds_alternative<T>(value); 
        }
        
        bool is_ptr() const { 
            return std::holds_alternative<std::shared_ptr<void>>(value) && std::get<std::shared_ptr<void>>(value) != nullptr; 
        }
        
        template<typename T>
        bool is_ptr() const { 
            return is_ptr() && ptr_type && *ptr_type == typeid(T); 
        }

        bool is_raw_ptr() const { 
            return std::holds_alternative<void*>(value) && std::get<void*>(value) != nullptr; 
        }

        template<typename T>
        bool is_raw_ptr() const { 
            return is_raw_ptr() && ptr_type && *ptr_type == typeid(T); 
        }


        // Accessors //
        template<typename T>
        decltype(auto) as() const {
            if constexpr (std::is_pointer_v<T>) return as_raw_ptr<std::remove_pointer_t<T>>();
            else return (std::get<T>(value));
        }

        template<typename T>
        std::shared_ptr<T> as_ptr() const {
            if (!is_ptr<T>()) return nullptr;
            return std::static_pointer_cast<T>(std::get<std::shared_ptr<void>>(value));
        }

        template<typename T>
        T* as_raw_ptr() const {
            if (!is_raw_ptr()) return nullptr;
            if (ptr_type && *ptr_type != typeid(T)) return nullptr;
            return static_cast<T*>(std::get<void*>(value));
        }


        // Converters //
        template<typename T = void>
        godot::Variant to_variant() const {
            return std::visit([](auto&& v) -> godot::Variant {
                using V = std::decay_t<decltype(v)>;
                if constexpr (std::is_same_v<V, std::nullptr_t>)              return godot::Variant();
                else if constexpr (std::is_same_v<V, bool>)                   return v;
                else if constexpr (std::is_same_v<V, int32_t>)                return (int64_t)v;
                else if constexpr (std::is_same_v<V, int64_t>)                return v;
                else if constexpr (std::is_same_v<V, float>)                  return (double)v;
                else if constexpr (std::is_same_v<V, double>)                 return v;
                else if constexpr (std::is_same_v<V, std::string>)            return godot::String(v.c_str());
                else if constexpr (std::is_same_v<V, void*>)                  return godot::Variant();
                else if constexpr (std::is_same_v<V, std::shared_ptr<void>>)  return godot::Variant();
                else if constexpr (std::is_same_v<V, std::shared_ptr<Stack>>) return v ? v -> to_dict() : godot::Variant();
                return godot::Variant();
            }, value);
        }
        
        template<typename T = void>
        static Stack_Value from_variant(const godot::Variant& v, int depth = 0) {
            if (depth > stack_max_depth) return Stack_Value(nullptr);
            switch (v.get_type()) {
                case godot::Variant::NIL:    return Stack_Value(nullptr);
                case godot::Variant::BOOL:   return Stack_Value((bool)v);
                case godot::Variant::INT:    return Stack_Value((int32_t)(int64_t)v);
                case godot::Variant::FLOAT:  return Stack_Value((double)v);
                case godot::Variant::STRING: return Stack_Value(std::string(((godot::String)v).utf8().get_data()));
                case godot::Variant::ARRAY: {
                    const godot::Array arr = v;
                    auto nested = std::make_shared<Stack>();
                    nested -> array.reserve(arr.size());
                    for (int i = 0; i < arr.size(); ++i) nested -> array.push_back(Stack_Value::from_variant(arr[i], depth + 1));
                    return Stack_Value(std::move(nested));
                }
                case godot::Variant::DICTIONARY:
                    return Stack_Value(std::make_shared<Stack>(Stack::from_dict((godot::Dictionary)v, depth + 1)));
                default: return Stack_Value(nullptr);
            }
        }


        // Equality //
        template<typename T = void>
        bool operator==(const Stack_Value& other) const {
            if (value.index() != other.value.index()) return false;
            return std::visit([&](auto&& lhs) -> bool {
                using V = std::decay_t<decltype(lhs)>;
                const auto& rhs = std::get<V>(other.value);
                if constexpr (std::is_same_v<V, std::shared_ptr<Stack>>) {
                    if (!lhs && !rhs) return true;
                    if (!lhs || !rhs) return false;
                    return *lhs == *rhs;
                }
                else if constexpr (std::is_same_v<V, std::shared_ptr<void>>) return lhs == rhs;
                else return lhs == rhs;
            }, value);
        }
        bool operator!=(const Stack_Value& other) const { return !(*this == other); }
    };

    struct Stack {
        std::vector<Stack_Value> array;
        std::map<std::string, Stack_Value> object;


        // Constructors //
        Stack() = default;
        Stack(std::initializer_list<Stack_Value> arr) : array(arr) {}


        // Accessors //
        bool empty() const {
            return array.empty() && object.empty();
        }

        bool has(const std::string& key) const {
            return object.find(key) != object.end();
        }

        const Stack_Value* get(const std::string& key) const {
            auto it = object.find(key);
            return it != object.end() ? &it -> second : nullptr;
        }

        Stack_Value* get(const std::string& key) {
            auto it = object.find(key);
            return it != object.end() ? &it -> second : nullptr;
        }

        void clear() {
            array.clear();
            object.clear();
        }


        // Packet //
        bool is_packet(const std::string& type) const {
            auto it = object.find("packet");
            return it != object.end() && it -> second.is<std::string>() && it -> second.as<std::string>() == type;
        }

        static Stack make_packet(const std::string& type, std::vector<Stack_Value> args = {}) {
            Stack packet;
            packet.object["packet"] = Stack_Value(type);
            for (auto& a : args) packet.array.push_back(std::move(a));
            return packet;
        }


        // Converters //
        godot::Dictionary to_dict() const {
            godot::Dictionary dict;
            godot::Array arr;
            arr.resize(static_cast<int>(array.size()));
            for (int i = 0; i < static_cast<int>(array.size()); ++i) arr[i] = array[i].to_variant();
            dict["array"] = arr;
            godot::Dictionary obj;
            for (const auto& [key, sv] : object) obj[godot::String(key.c_str())] = sv.to_variant();
            dict["object"] = obj;
            return dict;
        }

        static Stack from_dict(const godot::Dictionary& dict, int depth = 0) {
            Stack stack;
            if (depth > stack_max_depth) return stack;
            if (dict.has("array") && dict["array"].get_type() == godot::Variant::ARRAY) {
                const godot::Array arr = dict["array"];
                stack.array.reserve(arr.size());
                for (int i = 0; i < arr.size(); ++i) stack.array.push_back(Stack_Value::from_variant(arr[i], depth + 1));
            }
            if (dict.has("object") && dict["object"].get_type() == godot::Variant::DICTIONARY) {
                const godot::Dictionary obj = dict["object"];
                const godot::Array keys = obj.keys();
                for (int i = 0; i < keys.size(); ++i) {
                    std::string key = ((godot::String)keys[i]).utf8().get_data();
                    stack.object[key] = Stack_Value::from_variant(obj[keys[i]], depth + 1);
                }
            }
            return stack;
        }


        // Equality //
        bool operator==(const Stack& other) const { return (array == other.array) && (object == other.object); }
        bool operator!=(const Stack& other) const { return !(*this == other); }
    };
}
