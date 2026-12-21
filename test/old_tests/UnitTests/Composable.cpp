#include "pch.h"
#include "catch.hpp"
#include "winrt/Composable.h"
#include "winrt/Component.h"

using namespace winrt;
using namespace Windows::Foundation;
using namespace Composable;

using namespace std::string_view_literals;

namespace
{
    constexpr auto Base_VirtualMethod{ L"Base::VirtualMethod"sv };
    constexpr auto Base_OverridableMethod{ L"Base::OverridableMethod"sv };
    constexpr auto Base_OverridableVirtualMethod{ L"Base::OverridableVirtualMethod"sv };
    constexpr auto Base_OverridableNoexceptMethod{ 42 };
    constexpr auto Base_ProtectedMethod{ static_cast<int32_t>(0xDEADBEEF) };

    constexpr auto Derived_VirtualMethod{ L"Derived::VirtualMethod"sv };
    constexpr auto Derived_OverridableVirtualMethod{ L"Derived::OverridableVirtualMethod"sv };

    constexpr auto OverriddenBase_OverridableMethod{ L"OverriddenBase::OverridableMethod"sv };
    constexpr auto OverriddenBase_OverridableVirtualMethod{ L"OverriddenBase::OverridableVirtualMethod"sv };
    constexpr auto OverriddenBase_OverridableNoexceptMethod{ 1337 };
}

TEST_CASE("Composable.Base")
{
    Base base;
    REQUIRE(base.VirtualMethod() == Base_VirtualMethod);
    REQUIRE(base.CallOverridableMethod() == Base_OverridableMethod);
    REQUIRE(base.CallOverridableVirtualMethod() == Base_OverridableVirtualMethod);
    REQUIRE(base.CallOverridableNoexceptMethod() == Base_OverridableNoexceptMethod);
}

TEST_CASE("Composable.OverriddenBase")
{
    {
        struct OverriddenBase : BaseT<OverriddenBase>
        {
        };
        auto object = make<OverriddenBase>();
        REQUIRE(object.VirtualMethod() == Base_VirtualMethod);
        REQUIRE(object.CallOverridableMethod() == Base_OverridableMethod);
        REQUIRE(object.CallOverridableVirtualMethod() == Base_OverridableVirtualMethod);
        REQUIRE(object.CallOverridableNoexceptMethod() == Base_OverridableNoexceptMethod);
    }
    {
        struct OverriddenBase : BaseT<OverriddenBase>
        {
            hstring OverridableMethod() const
            {
                return hstring(OverriddenBase_OverridableMethod);
            }

            hstring OverridableVirtualMethod() const
            {
                return hstring(OverriddenBase_OverridableVirtualMethod);
            }

            int32_t OverridableNoexceptMethod() const noexcept
            {
                return OverriddenBase_OverridableNoexceptMethod;
            }

            int32_t CallProtectedMethod()
            {
                return ProtectedMethod();
            }
        };

        auto object_self = make_self<OverriddenBase>();
        auto object = object_self.as<Base>();
        REQUIRE(object.VirtualMethod() == Base_VirtualMethod);
        REQUIRE(object.CallOverridableMethod() == OverriddenBase_OverridableMethod);
        REQUIRE(object.CallOverridableVirtualMethod() == OverriddenBase_OverridableVirtualMethod);
        REQUIRE(object.CallOverridableNoexceptMethod() == OverriddenBase_OverridableNoexceptMethod);
        REQUIRE(object_self->CallProtectedMethod() == Base_ProtectedMethod);
    }
    {
        const std::wstring OverridableMethodResult = std::wstring(OverriddenBase_OverridableMethod) + L"=>" + Base_OverridableMethod.data();
        const std::wstring OverridableVirtualMethodResult = std::wstring(OverriddenBase_OverridableVirtualMethod) + L"=>" + Base_OverridableVirtualMethod.data();
        const int32_t OverridableNoexceptMethodResult = OverriddenBase_OverridableNoexceptMethod + Base_OverridableNoexceptMethod;

        struct OverriddenBase : BaseT<OverriddenBase>
        {
            hstring OverridableMethod() const
            {
                return OverriddenBase_OverridableMethod + L"=>" + BaseT<OverriddenBase>::OverridableMethod();
            }

            hstring OverridableVirtualMethod() const
            {
                return OverriddenBase_OverridableVirtualMethod + L"=>" + BaseT<OverriddenBase>::OverridableVirtualMethod();
            }

            int32_t OverridableNoexceptMethod() const noexcept
            {
                return OverriddenBase_OverridableNoexceptMethod + BaseT<OverriddenBase>::OverridableNoexceptMethod();
            }
        };
        auto object = make<OverriddenBase>();
        REQUIRE(object.VirtualMethod() == Base_VirtualMethod);
        REQUIRE(object.CallOverridableMethod() == OverridableMethodResult);
        REQUIRE(object.CallOverridableVirtualMethod() == OverridableVirtualMethodResult);
        REQUIRE(object.CallOverridableNoexceptMethod() == OverridableNoexceptMethodResult);
    }
}

TEST_CASE("Composable.Derived")
{
    Derived obj{ L"Foo" };
    REQUIRE(obj.Name() == L"Foo");
    REQUIRE(obj.VirtualMethod() == Derived_VirtualMethod);
    REQUIRE(obj.CallOverridableMethod() == Base_OverridableMethod);
    REQUIRE(obj.CallOverridableVirtualMethod() == Derived_OverridableVirtualMethod);
    REQUIRE(obj.CallOverridableNoexceptMethod() == Base_OverridableNoexceptMethod);
    REQUIRE(obj.CallProtectedMethod() == Base_ProtectedMethod);
}

namespace
{
    // Check for implicit conversions to base types/interfaces from unsealed projection types
    void CallIBase(Composable::IBase const&) {}
    void CallBase(Composable::Base const&) {}
    void CallIDerived(Composable::IDerived const&) {}
    void CallDerived(Composable::Derived const&) {}

    struct Foo : Composable::BaseT<Foo> {};

    void TestCalls(Foo const& obj)
    {
        CallIBase(obj);
        CallBase(obj);
    }

    struct Bar : Composable::DerivedT<Bar> {};

    void TestCalls(Bar const& obj)
    {
        CallIBase(obj);
        CallBase(obj);
        CallIDerived(obj);
        CallDerived(obj);
    }

    template <typename T, typename = void>
    struct has_ProtectedMember : std::false_type { };

    template <typename T>
    struct has_ProtectedMember<T, std::enable_if_t<std::is_member_function_pointer_v<decltype(&T::ProtectedMember)>>> : std::true_type { };

    // make sure we can't access protected members directly
    static_assert(!has_ProtectedMember<Composable::Base>::value);
    static_assert(!has_ProtectedMember<Composable::Derived>::value);
    static_assert(!has_ProtectedMember<Foo>::value);
    static_assert(!has_ProtectedMember<Bar>::value);

    // make sure we can't implicitly convert to IBaseProtected
    static_assert(!std::is_convertible_v<Composable::Base, Composable::IBaseProtected>);
    static_assert(!std::is_convertible_v<Composable::Derived, Composable::IBaseProtected>);
    static_assert(!std::is_convertible_v<Foo, Composable::IBaseProtected>);
    static_assert(!std::is_convertible_v<Bar, Composable::IBaseProtected>);
}

TEST_CASE("Composable conversions")
{
    TestCalls(*make_self<Foo>());
    TestCalls(*make_self<Bar>());
}

TEST_CASE("Composable get_interfaces")
{
    struct Foo : Composable::BaseT<Foo, IStringable> {
        hstring ToString() const { return L"Foo"; }
    };

    auto obj = make<Foo>();
    auto iids = winrt::get_interfaces(obj);
    // BaseOverrides IID gets repeated twice. There are only 4 unique interfaces.
    REQUIRE(iids.size() == 5);
    REQUIRE(std::find(iids.begin(), iids.end(), guid_of<IBase>()) != iids.end());
    REQUIRE(std::find(iids.begin(), iids.end(), guid_of<IBaseProtected>()) != iids.end());
    REQUIRE(std::find(iids.begin(), iids.end(), guid_of<IBaseOverrides>()) != iids.end());
    REQUIRE(std::find(iids.begin(), iids.end(), guid_of<IStringable>()) != iids.end());
}

namespace
{
    // A base class unrelated to C++/WinRT, with state and virtual functions, ahead of the composable base
    struct OtherBase
    {
        virtual ~OtherBase() = default;

        virtual int32_t OtherValue() const
        {
            return m_value;
        }

        int32_t m_value{ 7 };
        void* m_pointers[3]{};
    };

    struct OtherFirstBase : OtherBase, BaseT<OtherFirstBase>
    {
        hstring OverridableMethod() const
        {
            return L"OtherFirstBase";
        }

        int32_t CallProtectedMethod()
        {
            return ProtectedMethod();
        }
    };

    struct OtherFirstDerived : OtherBase, DerivedT<OtherFirstDerived>
    {
        OtherFirstDerived() : DerivedT<OtherFirstDerived>(L"OtherFirstDerived")
        {
        }
    };

    // A class template between the implementation type and its composable base
    template <typename T>
    struct Intermediate : OtherBase, T
    {
        int32_t IntermediateValue() const
        {
            return this->OtherValue() + 1;
        }
    };

    struct IntermediateBase : Intermediate<BaseT<IntermediateBase>>
    {
    };
}

TEST_CASE("Composable other bases")
{
    // The members that BaseT<D> and DerivedT<D> provide must reach the composed object whatever else the implementation
    // type derives from, and in whichever order.
    {
        auto self = make_self<OtherFirstBase>();
        REQUIRE(self->OtherValue() == 7);
        REQUIRE(self->VirtualMethod() == Base_VirtualMethod);
        REQUIRE(self->CallOverridableMethod() == L"OtherFirstBase");
        REQUIRE(self->OverridableVirtualMethod() == Base_OverridableVirtualMethod);
        REQUIRE(self->OverridableNoexceptMethod() == Base_OverridableNoexceptMethod);
        REQUIRE(self->CallProtectedMethod() == Base_ProtectedMethod);

        Base base = *self;
        REQUIRE(base.CallOverridableMethod() == L"OtherFirstBase");
        IBase ibase = *self;
        REQUIRE(ibase.VirtualMethod() == Base_VirtualMethod);
    }
    {
        auto self = make_self<OtherFirstDerived>();
        REQUIRE(self->OtherValue() == 7);
        REQUIRE(self->Name() == L"OtherFirstDerived");
        REQUIRE(self->VirtualMethod() == Derived_VirtualMethod);
        REQUIRE(self->CallOverridableVirtualMethod() == Derived_OverridableVirtualMethod);
        REQUIRE(self->CallProtectedMethod() == Base_ProtectedMethod);

        Derived derived = *self;
        REQUIRE(derived.Name() == L"OtherFirstDerived");
        Base base = *self;
        REQUIRE(base.VirtualMethod() == Derived_VirtualMethod);
    }
    {
        auto self = make_self<IntermediateBase>();
        REQUIRE(self->IntermediateValue() == 8);
        REQUIRE(self->VirtualMethod() == Base_VirtualMethod);
        REQUIRE(self->CallOverridableMethod() == Base_OverridableMethod);
    }
}

namespace
{
    // A nested implements type in the implements list gives the implementation type its root, and so m_inner
    struct NestedStringable : implements<NestedStringable, IStringable, composing>
    {
        hstring ToString() const
        {
            return L"NestedStringable";
        }
    };

    struct NestedBase : BaseT<NestedBase, NestedStringable>
    {
        hstring OverridableMethod() const
        {
            return L"NestedBase=>" + BaseT<NestedBase, NestedStringable>::OverridableMethod();
        }

        int32_t CallProtectedMethod()
        {
            return ProtectedMethod();
        }

        void ResetInner()
        {
            this->m_inner = nullptr;
        }
    };

    // BaseT<D> names its overridable interfaces, as when IBaseOverridesT<D> provided their default implementations
    static_assert(std::is_same_v<Foo::IBaseOverrides, IBaseOverrides>);
    static_assert(std::is_same_v<NestedBase::IBaseOverrides, IBaseOverrides>);

    // An implementation type can list another one that composes a different class through its own nested implements
    // type. Both constructors create their inner object into the same m_inner, so the later one gives the mixins of both
    // layers its inner object, as when each layer reached the composed object through m_inner. XAML can't run here, so
    // make<> only instantiates the constructors.
    struct NestedTemplateSelector :
        winrt::Windows::UI::Xaml::Controls::DataTemplateSelectorT<NestedTemplateSelector, NestedStringable>
    {
    };

    struct DoublyNestedStyleSelector :
        winrt::Windows::UI::Xaml::Controls::StyleSelectorT<DoublyNestedStyleSelector, NestedTemplateSelector>
    {
    };

    static_assert(!std::is_void_v<decltype(make<DoublyNestedStyleSelector>())>);
}

TEST_CASE("Composable nested implements")
{
    // The members that BaseT<D> provides reach the composed object, which the nested implements type's root holds
    auto self = make_self<NestedBase>();
    REQUIRE(self->VirtualMethod() == Base_VirtualMethod);
    REQUIRE(self->CallOverridableMethod() == std::wstring(L"NestedBase=>") + Base_OverridableMethod.data());
    REQUIRE(self->OverridableVirtualMethod() == Base_OverridableVirtualMethod);
    REQUIRE(self->CallProtectedMethod() == Base_ProtectedMethod);

    Base base = *self;
    REQUIRE(base.CallOverridableMethod() == std::wstring(L"NestedBase=>") + Base_OverridableMethod.data());
    REQUIRE(base.as<IStringable>().ToString() == L"NestedStringable");

    // The mixins hold a reference of their own to the composed object, so they don't reach a released object if
    // m_inner is reset
    self->ResetInner();
    REQUIRE(self->VirtualMethod() == Base_VirtualMethod);
}

namespace
{
    // Requiring's overridable interface requires IRequired, so these get its default implementation as well
    struct RequiringDefaults : RequiringT<RequiringDefaults>
    {
    };

    struct RequiringOverride : RequiringT<RequiringOverride>
    {
        hstring RequiredMethod() const
        {
            return L"RequiringOverride=>" + RequiringT<RequiringOverride>::RequiredMethod();
        }
    };
}

TEST_CASE("Composable required overridable interface")
{
    // Requiring calls the outer object's IRequired, whose default implementation calls Requiring's own
    auto defaults = make_self<RequiringDefaults>();
    REQUIRE(defaults->RequiredMethod() == L"Requiring::RequiredMethod");
    REQUIRE(defaults->CallRequiredMethod() == L"Requiring::RequiredMethod");

    auto overriding = make_self<RequiringOverride>();
    REQUIRE(overriding->CallRequiredMethod() == L"RequiringOverride=>Requiring::RequiredMethod");
}

TEST_CASE("Composable nested implements in a component")
{
    // A component type whose base class is in another component gets the base class's members and default
    // implementations from the same mixins, which reach the composed object when it lists a nested implements type
    Component::CustomNested nested;
    REQUIRE(nested.CallVirtualMethod() == Base_VirtualMethod);
    REQUIRE(nested.Name() == L"CustomNested");

    Base base = nested;
    REQUIRE(base.CallOverridableMethod() == Base_OverridableMethod);
    REQUIRE(base.as<IStringable>().ToString() == L"CustomNested");

    // A component type can construct through a constructor that its _base inherits from the nested implements type,
    // which composes the base class itself
    Component::CustomNested named(1);
    REQUIRE(named.CallVirtualMethod() == Base_VirtualMethod);
    REQUIRE(named.Name() == L"CustomNestedStringable");
}
