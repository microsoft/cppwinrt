# C++/WinRT Consume Mixins: Design & Measurements

This document describes a change to the code that cppwinrt generates to give projected types their methods and
conversions: the CRTP *consume templates* (`impl::consume_t<D, I>`, `impl::require<D, I...>`, `impl::base<D, B...>`)
are replaced with non-template *consume mixins*. It records the goals, the stages in which the change lands, the
generated code before and after for each part of the design, the alternatives that were measured, the results across
build scenarios, compatibility notes, and future work.

It is intended for cppwinrt maintainers and contributors. It assumes familiarity with using C++/WinRT, but not with the
generated headers: [Background](#background) introduces them, and each part of the [Design](#design) shows the generated
code before and after the change.

## Summary

Consuming the projection no longer stamps out a specialization of every consume template for every type that inherits
it. Each interface instead gets a few plain structs (templated only on the interface's own generic parameters) that are
shared by every type that exposes the interface. Object layout and the public surface of projected types are unchanged,
behavior differs only by one fewer `QueryInterface` call in one case, and name collisions remain ambiguous exactly as
before (see [Compatibility](#compatibility)).

Projection of the Windows platform metadata, MSVC 14.51 (VS 2026), C++17, median of 3 runs, except the Windows
Terminal rows, which are builds of a real app (C++20; median of 3 Release and 2 Debug builds), described in
[Windows Terminal](#windows-terminal) and [Windows Terminal with C++20 modules](#windows-terminal-with-c20-modules).
The other rows are defined in [Measurement setup](#measurement-setup). In brief:
the *Blank App PCH* is a precompiled header of the ten `winrt/` headers that the `pch.h` of Visual Studio's *Blank App
(C++/WinRT)* template includes, and the *`Windows.UI.Xaml.Controls.h` TU* is a source file that includes only that
header, compiled without a PCH.

| | master | consume mixins | change |
|-|-|-|-|
| Blank App PCH, Debug: time / size / peak memory | 22.4 s / 1,130 MB / 1,229 MB | 17.8 s / 798 MB / 895 MB | -20% / -29% / -27% |
| Blank App PCH, Release `/O2 /GL`: time / size + `pch.obj` / peak memory | 21.2 s / 1,118 + 135 MB / 1,138 MB | 16.6 s / 785 + 102 MB / 811 MB | -22% / -29% / -29% |
| `Windows.UI.Xaml.Controls.h` TU, Debug: time / peak memory | 17.5 s / 991 MB | 12.9 s / 696 MB | -26% / -30% |
| PCH of the 62 headers of the `Windows.ApplicationModel` module (non-XAML), Debug: time / size / peak memory | 17.3 s / 750 MB / 832 MB | 15.7 s / 641 MB / 715 MB | -9% / -15% / -14% |
| C++20 modules, Blank App import closure (67 modules), Debug: IFC bytes / critical path / peak memory | 229 MB / 58-59 s / 1,230 MB | 176 MB / 51-52 s / 1,034 MB | -23% / -12% / -16% |
| clang-cl 22, Blank App PCH: time / size / peak memory | 11.0 s / 163 MB / 1,454 MB | 9.2 s / 112 MB / 853 MB | -17% / -31% / -41% |
| Windows Terminal, full Release build (`OpenConsole.slnx`, 16 parallel builds): time / peak memory of the build / build outputs | 931 s / 16.7 GB / 41.3 GB | 867 s / 13.7 GB / 36.1 GB | -7% / -18% / -12% |
| Windows Terminal, full Debug build: time / peak memory of the build / build outputs | 834 s / 17.7 GB / 40.6 GB | 768 s / 14.0 GB / 35.2 GB | -8% / -21% / -13% |
| Windows Terminal with C++20 modules (prototype), full Release build: time / peak memory of the build / IFCs / build outputs | 982 s / 9.26 GB / 363 MB / 27.4 GB | 982 s / 9.11 GB / 253 MB / 26.9 GB | 0% / -2% / -30% / -2% |

These measure the prototype that the pull requests of the [Roadmap](#roadmap) implement. With the last of them, the Blank
App PCH measured -22% / -29% / -28% (C++17) and -21% / -27% / -25% (C++20) against master, and the
`Windows.UI.Xaml.Controls.h` TU -26% (C++17) and -24% (C++20) in time, with MSVC 14.52, median of 5 runs, alternated.

No new warnings (MSVC `/Wall` x64 and x86, `/analyze`, clang `-Wall -Wextra`), identical runtime behavior under MSVC
and clang, no runtime regressions, and the test matrix of CI passes, including component authoring and fast ABI (see
[Results](#results) and [Validation](#validation)). Windows Terminal, which authors XAML controls on top of WinUI 2,
builds without source changes and passes the same unit tests (see [Windows Terminal](#windows-terminal)). A prototype
of Terminal that imports the projection as C++20 modules compiles the projection only once per build; there the change
shrinks the modules by 28-42%, but the build's CPU time and peak memory by only 2% (see
[Windows Terminal with C++20 modules](#windows-terminal-with-c20-modules)). Every runtime class and composable
implementation type checks the layout the mixins rely on at compile time (see
[Layout guarantees](#layout-guarantees-and-their-checks)).

## Roadmap

The change lands in master in five stages, each one or more pull requests that build and pass CI on their own:

1. **Tests and layout checks.** Tests for behavior that the later stages must preserve (see
   [Test suites](#test-suites)), and the generated layout checks of runtime classes (see
   [Layout guarantees](#layout-guarantees-and-their-checks)).
2. **Iteration.** Each type that is iterable or requires an iterable declares its own `begin()` and `end()` (see
   [Iteration](#iteration-begin-and-end)).
3. **QueryInterface and result-check helpers** without per-type template machinery (see
   [QueryInterface helpers](#queryinterface-helpers-and-error-reporting)).
4. **Projected types.** Interfaces call their own ABI through non-template `direct_X` mixins, which also get the
   [members that cppwinrt adds](#async-get-wait_for-and-other-members-cppwinrt-adds), including the iterator operators;
   required interfaces go through shared `require_X` mixins, with using-declarations ordered by namespace (see
   [Name collisions stay ambiguous](#name-collisions-stay-ambiguous)); and runtime classes use `require_X` and
   `base_C`.
5. **Composable implementation types and components** use the mixins (see
   [Composable implementation types](#composable-implementation-types)), and the CRTP consume templates are removed.

Until the last pull request of stage 5, the generated headers keep the consume templates for the types that don't use the
mixins yet. In this document, *master* is the design before the change, and *consume mixins* is a complete
implementation of the design; the measurements compare the two.

## Motivation

### Priorities

Large XAML projects build several projects in parallel, each with a precompiled header that includes the XAML
headers. The goals of this work, in priority order:

1. **Bytes written to disk.** PCHs (and module IFCs) of a gigabyte or more cost time to write and read and exhaust disk
   space in constrained build environments.
2. **Wall-clock time.** The PCH is usually the first item in a project, builds single-threaded, and blocks the rest of
   the project. Cumulative per-TU time also matters.
3. **Peak memory.** Parallel builds (`msbuild /m`, `cl /MP`) run out of memory, so customers limit parallelism, which
   makes builds slower.

Constraints: no degradation of app runtime behavior or performance; preserve the semantics of projected types
(automatic `QueryInterface` only when needed, implicit conversions to required interfaces and base classes, ambiguous
name collisions remain ambiguous with an actionable error, headers compile even when they contain ambiguous members);
prefer readability and usability over small savings. Disruptive changes are acceptable for savings of hundreds of
megabytes, not for kilobytes.

## Background

### Projected types are smart pointers

Every projected interface and runtime class is a smart pointer the size of one pointer: it holds one COM interface
pointer, in the `m_ptr` member it inherits from `winrt::Windows::Foundation::IUnknown`. A projected interface such as
`IDependencyObject2` holds an `IDependencyObject2` pointer. A runtime class holds a pointer to its *default interface*
and derives from the projected default interface, so `DependencyObject` holds an `IDependencyObject` pointer:

```cpp
struct IUnknown { /* AddRef, Release, as, try_as, ... */ private: impl::unknown_abi* m_ptr{}; };
struct IInspectable : IUnknown { /* constructors */ };
struct IDependencyObject : IInspectable, /* IDependencyObject's methods */ { /* constructors */ };
struct DependencyObject : IDependencyObject, /* methods and conversions of its other interfaces */ { /* constructors, statics */ };
```

A method of the interface that `m_ptr` points to is called directly through that interface's vtable. A method of any
other interface that the object implements needs a `QueryInterface` call for that interface first, then the call, then
a `Release` of the pointer that `QueryInterface` returned.

### What a projected type exposes

- An **interface** has its own methods and those of the interfaces it *requires* in metadata (`IVectorView<T>`
  requires `IIterable<T>`), and converts implicitly to those interfaces.
- A **runtime class** has the methods of its default interface; of the other interfaces it implements
  (`DependencyObject` also implements `IDependencyObject2`); and of all interfaces of its base classes. `Button` has the
  members of `ButtonBase`, `ContentControl`, `Control`, `FrameworkElement`, `UIElement` and `DependencyObject`: 30
  interfaces in all. A class converts implicitly to each of those interfaces and to each of its base classes.

Calls through a class's default interface go straight to the ABI; all others query first. The generated code decides
which at compile time.

### Terms

| term | meaning |
|-|-|
| ABI | the COM-level form of an interface. `impl::abi_t<I>` is the struct of `I`'s vtable functions, which take ABI types and return an `HRESULT` |
| default interface | the interface a runtime class object points to, usually `IClassName` |
| required interface | an interface whose members a type exposes besides its own (or its default interface's): for an interface, the interfaces it requires; for a class, its other interfaces and the interfaces of its base classes |
| exclusive interface | an interface marked `[exclusiveto(C)]` in metadata, which only class `C` implements |
| statics and factory interfaces | exclusive interfaces implemented by a class's activation factory, for its static members (`IGridStatics`) and constructors (`IButtonFactory`) |
| composable class | a runtime class that is not sealed, so it can be derived from, as most XAML classes |
| implementation type | a C++ type written with `winrt::implements`. One that derives from a composable class uses the generated base `XxxT<D>`: `struct MyButton : ButtonT<MyButton>` |
| overridable interface | an interface of a composable class that a derived type can implement to override behavior (`IControlOverrides::OnApplyTemplate`) |
| protected interface | an interface of a composable class that only derived types can call (`IControlProtected::DefaultStyleKey`) |
| CRTP | the curiously recurring template pattern: a base class template takes the derived type as a parameter (`struct Foo : Base<Foo>`), so the base can `static_cast` itself to the derived type |

### Where the generated code lives

Each namespace gets four headers:

| header | contents |
|-|-|
| `impl/<ns>.0.h` | ABI declarations and the consume templates (now the consume mixins) |
| `impl/<ns>.1.h` | interface types |
| `impl/<ns>.2.h` | runtime classes, structs, and delegates |
| `<ns>.h` | method bodies, and the implementation-type bases `XxxT<D>` |

`winrt/Windows.UI.Xaml.Controls.h` includes the headers of 62 namespaces.

The samples below are copied from the generated headers, with namespace qualifications shortened (mostly
`winrt::Windows::UI::Xaml::` removed), long lines wrapped, and long lists abridged.

## Design

Each part shows the code before the change, what made it costly, and the code after.

### Interface methods: `consume_X<D>` becomes `direct_X`

**Before.** For each interface `X`, cppwinrt generated a class template `consume_X<D>` that holds `X`'s methods. `D`
is the type that exposes them: `X` itself, or a class or interface that requires `X`. A trait specialization
`impl::consume<X>` maps `X` to its template, so that `impl::consume_t<D, X>` names `consume_X<D>`. The interface type
derives from `consume_t<X>`, which is `consume_X<X>`:

```cpp
// impl/Windows.UI.Xaml.0.h
template <typename D>
struct consume_Windows_UI_Xaml_IDependencyObject2
{
    auto RegisterPropertyChangedCallback(DependencyProperty const& dp, DependencyPropertyChangedCallback const& callback) const;
    auto UnregisterPropertyChangedCallback(DependencyProperty const& dp, std::int64_t token) const;
};
template <> struct consume<IDependencyObject2>
{
    template <typename D> using type = consume_Windows_UI_Xaml_IDependencyObject2<D>;
};

// impl/Windows.UI.Xaml.1.h
struct WINRT_IMPL_EMPTY_BASES IDependencyObject2 :
    Windows::Foundation::IInspectable,
    impl::consume_t<IDependencyObject2>
{
    IDependencyObject2(std::nullptr_t = nullptr) noexcept {}
    IDependencyObject2(void* ptr, take_ownership_from_abi_t) noexcept : Windows::Foundation::IInspectable(ptr, take_ownership_from_abi) {}
};
```

Each method passes the object, cast to `D`, and the ABI function to `impl::consume_general`:

```cpp
// Windows.UI.Xaml.h
template <typename D> auto consume_Windows_UI_Xaml_IDependencyObject2<D>::RegisterPropertyChangedCallback(
    DependencyProperty const& dp, DependencyPropertyChangedCallback const& callback) const
{
    std::int64_t result{};
    consume_general<IDependencyObject2, D>(static_cast<D const*>(this),
        &abi_t<IDependencyObject2>::RegisterPropertyChangedCallback, *(void**)(&dp), *(void**)(&callback), &result);
    return result;
}
```

`consume_general` (in `base_windows.h`) makes the choice at compile time. When `D` is `X`, the object points to `X`,
so it calls through `m_ptr`. Otherwise, it queries the object for `X`, throws if that fails, calls through the queried
pointer, and releases it:

```cpp
template <typename Base, typename Derive, typename MemberPointer, typename ...Args>
void consume_general(Derive const* d, MemberPointer mptr, Args&&... args)
{
    if constexpr (!std::is_same_v<Derive, Base>)
    {
        winrt::hresult _winrt_cast_result_code;
        auto const _winrt_casted_result = try_as_with_reason<Base, Derive const*>(d, _winrt_cast_result_code);
        check_hresult(_winrt_cast_result_code);
        auto const _winrt_abi_type = *(abi_t<Base>**)&_winrt_casted_result;
        check_hresult((_winrt_abi_type->*mptr)(std::forward<Args>(args)...));
    }
    else
    {
        auto const _winrt_abi_type = *(abi_t<Base>**)d;
        check_hresult((_winrt_abi_type->*mptr)(std::forward<Args>(args)...));
    }
}
```

`consume_noexcept` and `consume_noexcept_remove_overload` do the same for `noexcept` methods.

**Shortcomings.** `consume_X<D>` is instantiated for every type `D` that exposes `X` (see the next part), and each
instantiation declares all of `X`'s members. Yet the only thing that depends on `D` is the choice between calling
directly and querying first, which comes out the same for every `D` other than `X`. Member function bodies of a class
template are only instantiated when called, so the bodies were cheap (508 `consume_general` instantiations taking
0.14 s in the `Windows.UI.Xaml.Controls.h` TU). The class instantiations were not.

**After.** Each interface `X` gets a non-template struct `impl::direct_X` with `X`'s methods. Only `X` inherits it, so
its methods always call `X`'s ABI directly and have nothing to decide:

```cpp
// impl/Windows.UI.Xaml.0.h
struct direct_Windows_UI_Xaml_IDependencyObject2
{
    auto RegisterPropertyChangedCallback(DependencyProperty const& dp, DependencyPropertyChangedCallback const& callback) const;
    auto UnregisterPropertyChangedCallback(DependencyProperty const& dp, std::int64_t token) const;
};

// impl/Windows.UI.Xaml.1.h
struct WINRT_IMPL_EMPTY_BASES IDependencyObject2 :
    Windows::Foundation::IInspectable,
    impl::direct_Windows_UI_Xaml_IDependencyObject2
{
    // constructors as before
};

// Windows.UI.Xaml.h
inline auto direct_Windows_UI_Xaml_IDependencyObject2::RegisterPropertyChangedCallback(
    DependencyProperty const& dp, DependencyPropertyChangedCallback const& callback) const
{
    std::int64_t result{};
    impl::check_abi((*(abi_t<IDependencyObject2>**)this)->RegisterPropertyChangedCallback(*(void**)(&dp), *(void**)(&callback), &result));
    return result;
}
```

`*(abi_t<X>**)this` reads the object's `m_ptr` (see [How a mixin finds the object](#how-a-mixin-finds-the-object)), and
`check_abi` throws if the call failed (see [QueryInterface helpers and error reporting](#queryinterface-helpers-and-error-reporting)).
The call is qualified, because a parameter from metadata can be named `check_abi`.
Statics and constructors are unchanged: `Grid::GetRow` still calls
`impl::call_factory<Grid, IGridStatics>([&](IGridStatics const& f) { return f.GetRow(element); })`, where `f.GetRow` is
now `direct_..._IGridStatics::GetRow`.

### Required interfaces: `require_one<D, I>` becomes `require_X`

**Before.** A type `D` that requires interfaces `I...` derived from `impl::require<D, I...>` (in `base_meta.h`), which
derives from `require_one<D, I>` for each `I`. `require_one` provides the conversion to `I`, and `I`'s methods by
deriving from `consume_t<D, I>`; because `D` is not `I`, those methods take the query path of `consume_general`:

```cpp
template <typename D, typename I>
struct require_one : consume_t<D, I>
{
    operator I() const noexcept
    {
        return static_cast<D const*>(this)->template try_as<I>();
    }
};

template <typename D, typename... I>
struct WINRT_IMPL_EMPTY_BASES require : require_one<D, I>...
{};
```

**Shortcomings.** Every pair of a type and an interface it requires instantiates two class templates,
`require_one<D, I>` and `consume_X<D>`, which behave exactly like those of every other type that requires `X`: query
for `X`, then call. The XAML class hierarchy multiplies this. `FrameworkElement` requires 18 interfaces, and each of
the 141 classes in `Windows.UI.Xaml.Controls` that derive from it requires the same 18 again, plus its own (`Button`
requires 29). In the `Windows.UI.Xaml.Controls.h` TU, `/d1reportTime` (MSVC's front-end timing report) attributes this
much of the 15.3 s of front-end time to them:

| | instantiations | exclusive time |
|-|-|-|
| `consume_X<D>` | 15,809 | 2.63 s |
| `require_one<D, I>` | 8,401 | 0.82 s |
| `require<D, I...>`, `base<D, B...>`, `base_one<D, B>` | 3,639 | 0.52 s |

A PCH or module interface stores every one of these specializations, which is a large part of their size.

**After.** Each interface `X` that some type may require gets one non-template struct `impl::require_X`, shared by every
interface and class that requires `X`. It has the conversion to `X`, and a *forwarder* for each of `X`'s methods. A
forwarder calls `direct_X`'s method on the result of the private `winrt_impl_as()`, which queries the object for `X`,
and releases the result when that temporary is destroyed:

```cpp
// impl/Windows.UI.Xaml.0.h
struct require_Windows_UI_Xaml_IDependencyObject2
{
    operator IDependencyObject2() const noexcept;
    auto RegisterPropertyChangedCallback(DependencyProperty const& dp, DependencyPropertyChangedCallback const& callback) const;
    auto UnregisterPropertyChangedCallback(DependencyProperty const& dp, std::int64_t token) const;
private:
    IDependencyObject2 winrt_impl_as() const;
};

// impl/Windows.UI.Xaml.1.h, after the interface types are complete
inline require_Windows_UI_Xaml_IDependencyObject2::operator IDependencyObject2() const noexcept
{
    return { impl::try_as_abi<IDependencyObject2>(*(void* const*)this, impl::guid_v<IDependencyObject2>), take_ownership_from_abi };
}
inline IDependencyObject2 require_Windows_UI_Xaml_IDependencyObject2::winrt_impl_as() const
{
    return { impl::as_abi<IDependencyObject2>(*(void* const*)this, impl::guid_v<IDependencyObject2>), take_ownership_from_abi };
}

// Windows.UI.Xaml.h
inline auto require_Windows_UI_Xaml_IDependencyObject2::RegisterPropertyChangedCallback(
    DependencyProperty const& dp, DependencyPropertyChangedCallback const& callback) const
{
    return this->winrt_impl_as().direct_Windows_UI_Xaml_IDependencyObject2::RegisterPropertyChangedCallback(dp, callback);
}
```

The conversion uses `try_as_abi`, which returns null if the object doesn't implement `X`, as `try_as` did;
`winrt_impl_as()` uses `as_abi`, which throws, as `consume_general` did. The query is written once per mixin rather than
in each of its forwarders (see [Forwarders: shared query vs inline query](#forwarders-shared-query-vs-inline-query)).
A class derives from many mixins, each with its own `winrt_impl_as()`, but a forwarder's call finds its own mixin's,
because name lookup starts in the class that the forwarder is a member of. The `winrt_impl_` prefix, used for the
generator's other internal names, keeps it from colliding with a projected method, and calling it through `this->`
keeps a parameter of the forwarder from hiding it. A forwarder names `direct_X`'s method explicitly
(`.direct_Windows_UI_Xaml_IDependencyObject2::RegisterPropertyChangedCallback`, or `.direct_..._IVector<T>::GetAt` for
a generic `X`), so that the call always reaches `X`'s own method through `X`'s pointer. Otherwise, if an interface that
`X` requires had a method with the same name and parameters, `X`'s using-declarations (see
[Name collisions stay ambiguous](#name-collisions-stay-ambiguous)) would make the call ambiguous. A forwarder whose
method has output arrays clears them before the query (`winrt::put_abi(value); return this->winrt_impl_as()...`), as a
consume template's call clears them before `consume_general` queries, so that they are empty if the query fails.
However many types require `X`, a TU compiles `require_X` once.

### Base classes: `base_one<D, B>` becomes `base_C`

**Before.** A class `D` with base classes `B...` derived from `impl::base<D, B...>`, which derives from `base_one<D, B>`
for each `B` to provide the conversion to it:

```cpp
template <typename D, typename I>
struct base_one
{
    operator I() const noexcept
    {
        return static_cast<D const*>(this)->template try_as<I>();
    }
};

template <typename D, typename... I>
struct WINRT_IMPL_EMPTY_BASES base : base_one<D, I>...
{};
```

**Shortcomings.** As with `require_one`, there is one specialization per pair of class and base class, all doing the
same thing. `Button` has 6 base classes.

**After.** Each class `C` that can be derived from gets one non-template `impl::base_C`, shared by all classes derived
from `C`:

```cpp
// impl/Windows.UI.Xaml.0.h
struct base_Windows_UI_Xaml_DependencyObject
{
    operator DependencyObject() const noexcept;
};

// impl/Windows.UI.Xaml.2.h, after the classes are complete
inline base_Windows_UI_Xaml_DependencyObject::operator DependencyObject() const noexcept
{
    return { impl::try_as_abi<DependencyObject>(*(void* const*)this, impl::guid_v<IDependencyObject>), take_ownership_from_abi };
}
```

A `DependencyObject` holds its default interface, `IDependencyObject`, so the conversion queries for that interface.
`base_C` doesn't have the base class's methods. As before, a class lists the interfaces of its base classes among its
own required interfaces.

### A runtime class, before and after

Before:

```cpp
// impl/Windows.UI.Xaml.2.h
struct WINRT_IMPL_EMPTY_BASES DependencyObject : IDependencyObject,
    impl::require<DependencyObject, IDependencyObject2>
{
    DependencyObject(std::nullptr_t) noexcept {}
    DependencyObject(void* ptr, take_ownership_from_abi_t) noexcept : IDependencyObject(ptr, take_ownership_from_abi) {}
};
struct WINRT_IMPL_EMPTY_BASES FrameworkElement : IFrameworkElement,
    impl::base<FrameworkElement, UIElement, DependencyObject>,
    impl::require<FrameworkElement, IFrameworkElement2, IFrameworkElement3, /* 14 more */, IDependencyObject, IDependencyObject2>
{
    // constructors, statics
};
```

After:

```cpp
// impl/Windows.UI.Xaml.2.h
struct WINRT_IMPL_EMPTY_BASES DependencyObject : IDependencyObject,
    impl::require_Windows_UI_Xaml_IDependencyObject2
{
    // unchanged
};
struct WINRT_IMPL_EMPTY_BASES FrameworkElement : IFrameworkElement,
    impl::base_Windows_UI_Xaml_UIElement, impl::base_Windows_UI_Xaml_DependencyObject,
    impl::require_Windows_UI_Xaml_IFrameworkElement2, impl::require_Windows_UI_Xaml_IFrameworkElement3, /* 14 more */,
    impl::require_Windows_UI_Xaml_IDependencyObject, impl::require_Windows_UI_Xaml_IDependencyObject2
{
    // unchanged
};
```

The classes list the same interfaces and base classes, in the same order. With `FrameworkElement fe`:

| expression | before | after |
|-|-|-|
| `fe.Width()`, a method of the default interface `IFrameworkElement` | `consume_..._IFrameworkElement<IFrameworkElement>::Width`: direct call | `direct_..._IFrameworkElement::Width`: direct call |
| `fe.RegisterPropertyChangedCallback(dp, cb)`, a method of `IDependencyObject2` | `consume_..._IDependencyObject2<FrameworkElement>::RegisterPropertyChangedCallback`: query, call, release | `require_..._IDependencyObject2::RegisterPropertyChangedCallback`: query, call, release |
| `IDependencyObject2 i = fe;` | the conversion of `require_one<FrameworkElement, IDependencyObject2>`: query, null on failure | the conversion of `require_..._IDependencyObject2`: the same |
| `UIElement u = fe;` | the conversion of `base_one<FrameworkElement, UIElement>`: query for `UIElement`'s default interface | the conversion of `base_..._UIElement`: the same |
| `IFrameworkElement const& r = fe;` | derived-to-base reference, no query | the same |

### How a mixin finds the object

**Before.** The consume templates knew the type they were part of, and reached the object with
`static_cast<D const*>(this)`. The compiler adjusts the pointer for wherever the base class sits, so this didn't depend
on the object's layout. Every projected type already carried `WINRT_IMPL_EMPTY_BASES` (`__declspec(empty_bases)`), but
only to keep a type with many empty bases the size of one pointer: without it, MSVC applies the empty base optimization
to only one empty base, and the type grows with every other one.

**Why it changes.** Knowing `D` is exactly what requires a specialization per type.

**After.** The mixins are shared, so they don't know the type they are part of. They are empty base classes of the
projected object and read its pointer at their own address, `*(void* const*)this`, which is only correct if every mixin
is at offset 0, where `m_ptr` is. That holds because:

- `WINRT_IMPL_EMPTY_BASES` places all empty bases at offset 0 under the Microsoft C++ ABI, which MSVC and clang-cl (the
  compilers that cppwinrt's CI builds and tests the projection with) both use.
- C++ never places two base subobjects of the same type at the same address, so if a type had the same mixin twice,
  one of them would not be at offset 0. A class therefore lists only the interfaces that it doesn't already reach
  through its default interface, which inherits the mixins of those itself. Master already left those out of ordinary
  classes' lists; fast ABI classes now leave them out too.

Projected objects remain one pointer in size.

Compilers that use the Itanium C++ ABI instead, such as GCC and Clang targeting MinGW, would get no
`WINRT_IMPL_EMPTY_BASES` (it expands to nothing), but that ABI places empty bases at offset 0 unless two have the same
type, so the mixins would work there too. This is untested, as is all consumption of the projection with those
compilers: cppwinrt's CI only builds `cppwinrt.exe` itself with MinGW GCC, and the MinGW test jobs added in #1216 and
#1245 were removed in #1348.

### Layout guarantees and their checks

The mixins replace the compiler's pointer adjustment (`static_cast<D const*>(this)`) with an assumption about layout, so
the assumption is checked at compile time: a layout that breaks it is a build error, not a call through the wrong
pointer.

**What is assumed.** Every mixin of a projected interface or class is at the address of the object's `IUnknown::m_ptr`.
Every mixin of a composable implementation type is at the address of `m_inner`, the composed object (see
[Composable implementation types](#composable-implementation-types)).

**What guarantees it.** C++20 [class.mem]: "If a standard-layout class object has any non-static data members, its
address is the same as the address of its first non-static data member if that member is not a bit-field. Its address
is also the same as the address of each of its base class subobjects." A projected type is standard-layout as long as
no mixin appears twice and no mixin has state, and its first non-static data member is `m_ptr` (`IUnknown` is
standard-layout with `m_ptr` as its only member). MSVC doesn't follow this rule for several empty bases unless the class
has `__declspec(empty_bases)` (`WINRT_IMPL_EMPTY_BASES`); otherwise it gives each additional empty base its own bytes,
and the class grows. So *standard-layout and the size of a pointer* is exactly the property the mixins need.

**Other bases of an implementation type don't matter.** In `struct MyButton : Helper, ButtonT<MyButton>`, `Helper`
moves `ButtonT<MyButton>` within `MyButton`, but not the mixins relative to `m_inner`. Both are inside the
`root_implements_composing_outer` base subobject, and a non-virtual base class subobject has the same layout wherever it
is placed. When `MyButton` calls `Width(100)`, the compiler converts `this` to the `require_..._IFrameworkElement`
subobject along its unique path, as it converts to any base, wherever that subobject is.

**The checks.**

| where | check | instances |
|-|-|-|
| `impl/<ns>.2.h`, generated, one per runtime class | `static_assert(std::is_standard_layout_v<C> && sizeof(C) == sizeof(void*))` | 4,255 in the Windows projection |
| `base_implements.h`, constructor of `root_implements_composing_outer<true, Mixins>` | `std::is_empty_v<Mixins> && sizeof(Mixins) == 1`; the outer is standard-layout; the outer is the size of `IInspectable` | one per composable class that an implementation type derives from |
| `test/test/generic_types.cpp` | the class check, for 13 generic interface instantiations | test only |

The generated checks are in a namespace block at the end of each `.2.h`, which isn't exported from a module:

```cpp
namespace winrt::Windows::UI::Xaml
{
    static_assert(std::is_standard_layout_v<AdaptiveTrigger> && sizeof(AdaptiveTrigger) == sizeof(void*));
    static_assert(std::is_standard_layout_v<Application> && sizeof(Application) == sizeof(void*));
    // ...
}
```

Interfaces aren't checked one by one. An interface derives only from `IInspectable`, its own `direct_X`, and a
`require_R` for each interface it requires, so a mixin can't appear twice; and a systematic error in the interface
writer (such as a missing `WINRT_IMPL_EMPTY_BASES`) makes every class built on those interfaces fail its check. All
8,079 non-generic interfaces of the Windows projection pass the same check.

**Cost** (Blank App PCH, MSVC Debug, median of 5, variants alternated run by run): the class checks, 1,825 of which are
in the Blank App PCH, add 2.6 MB (+0.34%) and 2-3 MB of peak memory, and the time differences are within noise (under
0.2 s in C++17 and C++20). Checking every interface as well would add 13.1 MB (+1.7%) and 0.4 s (+2.3%) in C++17. The
compiler intrinsic `__is_standard_layout(C)` instead of the trait would reduce the size cost to 0.3 MB for the classes
and 5.0 MB for all types, which isn't worth giving up the standard trait.

**Verified to fire.** Each case patched one header of the generated projection, then compiled
`struct MyButton : ButtonT<MyButton> {}` and `make<MyButton>()` with MSVC and clang-cl:

| broken layout | MSVC and clang-cl |
|-|-|
| `FrameworkElement` without `WINRT_IMPL_EMPTY_BASES` | the class check fails (`sizeof`) |
| a class inherits a mixin twice (`DependencyObjectCollection` also lists `require_..._IIterable<DependencyObject>`, which it reaches through its default interface) | the class check fails (`is_standard_layout_v`) |
| a composable aggregate with state | "The consume mixins of a composable class must be stateless and all at offset 0." |
| a composable aggregate without `WINRT_IMPL_EMPTY_BASES` | the same, from `sizeof(Mixins) == 1` (MSVC also fails the outer's size check) |
| a field before `m_inner` in the composing outer | "The composing outer must hold nothing but the composed object." |
| a virtual function in the composing outer | the outer's standard-layout and size checks |

Removing `WINRT_IMPL_EMPTY_BASES` from the composing outer itself (from its partial specialization, its primary
template, or both) leaves the layout correct, and no check fires. That's because the outer's only empty base is
`Mixins`, and both compilers place a single empty base at offset 0 anyway.

**Aliasing.** The mixins read `m_ptr`, declared `impl::unknown_abi*`, through a `void*` lvalue (`*(void* const*)this`),
and `direct_X` reads it through an `abi_t<X>*` lvalue. Strictly, the standard doesn't allow accessing an object through
an lvalue of an unrelated pointer type ([basic.lval]), and no `static_assert` can check this. cppwinrt has always relied
on it: `get_abi`, `put_abi`, every argument passed as `*(void**)(&value)`, and master's `consume_general`
(`*(abi_t<Base>**)d`) do the same. It's safe with the supported compilers because neither does type-based alias
analysis by default: MSVC never does, and clang-cl passes `-relaxed-aliasing` unless `-fstrict-aliasing` is given
(checked with clang-cl 22 `-###` at `/O2` and `/Od`). This change adds no new kind of access.

### Which interfaces get mixins

**Before.** `consume_X<D>` was generated for every interface. A class template costs little until something
instantiates it, so templates of interfaces that nothing required were almost free.

**After.** The mixins are not templates, so every TU that includes a header fully compiles every mixin in it, and a PCH
stores them, whether or not anything uses them. The generator therefore emits mixins only where some type may need
them. It decides this from metadata, without knowing which headers a consumer will include:

- every interface gets `direct_X`, because its interface type inherits it;
- an interface gets `require_X` if it isn't exclusive to a class (anything may require it), if another interface
  requires it, or if its class implements it as anything but the default interface (including protected interfaces),
  or as the default interface of a class that can be derived from (derived classes require their base classes'
  default interfaces);
- statics and factory interfaces, which classes reach through `call_factory` rather than as required interfaces, get
  only `direct_X`, unless another interface requires them (`IFooStatics2` may require `IFooStatics`);
- an overridable interface gets `overrides_X`, and so does an interface that a class's overridable interface requires,
  which the class implements as overridable too, even if it isn't exclusive to the class (see
  [Composable implementation types](#composable-implementation-types));
- a class that has a default interface and isn't sealed gets `base_C`.

Emitting `require_X` for every interface instead adds about 15% to the header cost of the XAML closure (see
[Mixin scope](#mixin-scope)).

### Name collisions stay ambiguous

**Before.** A class can receive members with the same name from several interfaces.
`Windows.UI.Xaml.Controls.Maps.MapControl` has `Style()` from its default interface `IMapControl` (returning a
`MapStyle`) and `Style()` from `IFrameworkElement` (returning a `Windows.UI.Xaml.Style`). All the consume templates were
sibling base classes, and when a name comes from more than one interface, cppwinrt adds using-declarations to merge the
overload sets:

```cpp
// impl/Windows.UI.Xaml.Controls.Maps.2.h
struct WINRT_IMPL_EMPTY_BASES MapControl : IMapControl,
    impl::base<MapControl, Control, FrameworkElement, UIElement, DependencyObject>,
    impl::require<MapControl, IMapControl2, /* ... */, IFrameworkElement, /* ... */>
{
    // ...
    using IMapControl::Style;
    using impl::consume_t<MapControl, IFrameworkElement>::Style;
};
```

Overloads with different parameters resolve normally (`map.Style(MapStyle::Road)`, `map.Style(style)`). A call that
matches more than one with the same signature is an error at the call site; the header itself compiles. MSVC reports:

```
error C2668: 'winrt::impl::consume_Windows_UI_Xaml_IFrameworkElement<D>::Style': ambiguous call to overloaded function
note: could be 'auto winrt::impl::consume_Windows_UI_Xaml_IFrameworkElement<D>::Style(void) const'
note: or       'auto winrt::impl::consume_Windows_UI_Xaml_Controls_Maps_IMapControl<winrt::Windows::UI::Xaml::Controls::Maps::IMapControl>::Style(void) const'
note: while trying to match the argument list '()'
```

The developer disambiguates by converting explicitly, for example `static_cast<IMapControl const&>(map).Style()` or
`map.as<IFrameworkElement>().Style()`. This behavior must be kept: an ambiguous member must not silently prefer one
candidate, the header must compile when the member isn't called, and the error must be readable and actionable.

**After.** Every source of a member name is still a sibling base class at the same level: `direct_X` for the default
interface's methods (through `IMapControl`) and one `require_R` per required interface. The using-declarations name the
mixins, and the same call is rejected the same way:

```cpp
    using impl::require_Windows_UI_Xaml_IFrameworkElement::Style;
    using impl::direct_Windows_UI_Xaml_Controls_Maps_IMapControl::Style;
```

```
error C2668: 'winrt::impl::direct_Windows_UI_Xaml_Controls_Maps_IMapControl::Style': ambiguous call to overloaded function
note: could be 'winrt::Windows::UI::Xaml::Controls::Maps::MapStyle winrt::impl::direct_Windows_UI_Xaml_Controls_Maps_IMapControl::Style(void) const'
note: or       'winrt::Windows::UI::Xaml::Style winrt::impl::require_Windows_UI_Xaml_IFrameworkElement::Style(void) const'
note: while trying to match the argument list '()'
```

A name found in two bases without a using-declaration is still `C2385` (ambiguous access). Two rules keep this exact:

- Nothing that declares interface methods is layered. If one mixin derived from another, a member of the derived one
  would hide a base member with the same signature, silently preferring it.
- All candidates are non-templates, except the `auto_revoke` overloads, which are member templates on both sides (see
  [Events and auto_revoke](#events-and-auto_revoke)). Overload resolution prefers a non-template to an otherwise equal
  template, so mixing the two would silently pick one.

A conformance suite (12 placements of a colliding member, with the same and with different signatures) gives the same
results as master: every same-signature call is rejected. `MapControl::Style()` is the only such ambiguity in the
Windows platform projection.

The order of the using-declarations doesn't matter to name lookup, but it matters to MSVC 14.52 and later, which reject
a class (C3779, "a function that returns 'auto' cannot be used before it is defined") when the using-declaration of a
member whose `auto` return type is already deduced follows that of a same-signature member whose return type isn't
deduced yet; 14.44 accepts it. This is tracked as an MSVC regression in
[Developer Community issue 11194107](https://developercommunity.visualstudio.com/t/MSVC-C3779-on-same-signature-base-using-/11194107).
On master, both candidates were members of consume template specializations, which aren't deduced until a call
instantiates them, and that can't happen before the class body. A mixin's member is deduced as soon as its namespace's
header has been included: `require_Windows_UI_Xaml_IFrameworkElement::Style()` usually is by the time `MapControl` is
defined, because `Windows.UI.Xaml.h` is included first as a parent namespace (or imported as a module), and
`IMapControl::Style()` never is, because a namespace's definitions follow its `.1.h` and `.2.h`. So cppwinrt lists the
members of a header's own namespace last (first in `XxxT<D>`, which follows that namespace's definitions), and an
undeduced member never precedes a deduced one with the same signature. For that, a class's using-declarations name the
mixins that declare the members, `direct_X` and the `require_Y` of each interface that the default interface `X`
requires, rather than `X`, whose using-declaration would bring in all of them, in an order that the class can't choose.
A collision between members of two other namespaces could still depend on include order, but none exists in the Windows
SDK, the OS metadata, or WinUI 2.8. Declaring the mixins' methods with their return types would make the order
irrelevant, but `auto` makes calling a method whose namespace header isn't included a compile error rather than a link
error.

### Events and `auto_revoke`

**Before.** For each event `E` of interface `X`, the consume template declared three overloads: register a handler,
register it with `auto_revoke` (returning an `E_revoker` that removes the handler when destroyed), and remove a handler
by token:

```cpp
// impl/Windows.UI.Xaml.0.h, in consume_Windows_UI_Xaml_IUIElement<D>
using PointerPressed_revoker = impl::event_revoker<IUIElement, &impl::abi_t<IUIElement>::remove_PointerPressed>;
[[nodiscard]] auto PointerPressed(auto_revoke_t, Input::PointerEventHandler const& handler) const;

// Windows.UI.Xaml.h
template <typename D> auto consume_Windows_UI_Xaml_IUIElement<D>::PointerPressed(Input::PointerEventHandler const& handler) const
{
    winrt::event_token token{};
    consume_general<IUIElement, D>(static_cast<D const*>(this), &abi_t<IUIElement>::add_PointerPressed, *(void**)(&handler), put_abi(token));
    return token;
}
template <typename D> auto consume_Windows_UI_Xaml_IUIElement<D>::PointerPressed(auto_revoke_t, Input::PointerEventHandler const& handler) const
{
    return impl::make_event_revoker<D, PointerPressed_revoker>(this, PointerPressed(handler));
}
template <typename D> auto consume_Windows_UI_Xaml_IUIElement<D>::PointerPressed(winrt::event_token const& token) const noexcept
{
    consume_noexcept_remove_overload<IUIElement, D>(static_cast<D const*>(this), &abi_t<IUIElement>::remove_PointerPressed, impl::bind_in(token));
}
```

`make_event_revoker` constructs the revoker from `static_cast<D const&>(*this)`, converting `D` to `IUIElement`. For a
class such as `Button`, that is a second query, after the one that `consume_general` made to register the handler.

**After.** `direct_X` registers and removes through the ABI, and its `auto_revoke` overload constructs the revoker from
the interface itself. `require_X` queries once and calls `direct_X`'s overloads on the result:

```cpp
// impl/Windows.UI.Xaml.0.h, in direct_Windows_UI_Xaml_IUIElement and in require_Windows_UI_Xaml_IUIElement
template <typename = PointerPressed_revoker> [[nodiscard]] auto PointerPressed(auto_revoke_t, Input::PointerEventHandler const& handler) const;

// Windows.UI.Xaml.h
inline auto direct_Windows_UI_Xaml_IUIElement::PointerPressed(Input::PointerEventHandler const& handler) const
{
    winrt::event_token token{};
    impl::check_abi((*(abi_t<IUIElement>**)this)->add_PointerPressed(*(void**)(&handler), put_abi(token)));
    return token;
}
template <typename D> auto direct_Windows_UI_Xaml_IUIElement::PointerPressed(auto_revoke_t, Input::PointerEventHandler const& handler) const
{
    return D{ static_cast<IUIElement const&>(*this), PointerPressed(handler) };
}
inline auto direct_Windows_UI_Xaml_IUIElement::PointerPressed(winrt::event_token const& token) const noexcept
{
    (*(abi_t<IUIElement>**)this)->remove_PointerPressed(impl::bind_in(token));
}
template <typename D> auto require_Windows_UI_Xaml_IUIElement::PointerPressed(auto_revoke_t, Input::PointerEventHandler const& handler) const
{
    return this->winrt_impl_as().direct_Windows_UI_Xaml_IUIElement::template PointerPressed<D>(winrt::auto_revoke, handler);
}
```

The `auto_revoke` overloads are member templates in both mixins, so the revoker class
`impl::event_revoker<X, &remove_E>`, one specialization per event, is only instantiated for the events that a program
revokes automatically, as with master. `direct_X`'s overload constructs the revoker as its template parameter, so the
class is only instantiated with the overload, and `require_X`'s passes its template parameter on, so that its call depends
on it: Clang resolves a call that doesn't depend on a template parameter where the template is defined, and would
otherwise instantiate `direct_X`'s overload and the revoker's class to deduce the call's type, for every event of a
required interface. Making both sides templates also keeps collisions between them ambiguous. While the consume templates
remained (see [Roadmap](#roadmap)), their `auto_revoke` overloads were member templates too, so that their collisions
with the mixins' stayed ambiguous as well. The template parameter is unnamed in the declarations, and named `D` in the
definitions, a name that master already reserved, since every method was declared in a consume template
`consume_X<D>`. `require_X`'s forwarders call `this->winrt_impl_as()` and pass `winrt::auto_revoke`, which a parameter's
name can't hide either, so the mixins add no name that a parameter could collide with (see #1668). Registering with
`auto_revoke` through a required interface now queries once instead of twice; this is the only behavior change.

### Generic interfaces

**Before.** A generic interface's consume template took the interface's generic parameters after `D`, for example
`consume_Windows_Foundation_Collections_IVectorView<D, T>`, so it was instantiated for every pair of exposing type and
element type:

```cpp
// impl/Windows.Foundation.Collections.1.h
template <typename T>
struct WINRT_IMPL_EMPTY_BASES IVectorView :
    Windows::Foundation::IInspectable,
    impl::consume_t<IVectorView<T>>,
    impl::require<IVectorView<T>, IIterable<T>>
{
    // constructors
};
```

**After.** Generic mixins are templated only on the interface's generic parameters, so they are instantiated once per
element type, for all the types that expose them:

```cpp
// impl/Windows.Foundation.Collections.0.h
template <typename T>
struct direct_Windows_Foundation_Collections_IVectorView
{
    auto GetAt(std::uint32_t index) const;
    [[nodiscard]] auto Size() const;
    auto IndexOf(impl::param_type<T> const& value, std::uint32_t& index) const;
    auto GetMany(std::uint32_t startIndex, array_view<T> items) const;
};
template <typename T>
struct require_Windows_Foundation_Collections_IVectorView
{
    operator IVectorView<T>() const noexcept;
    // the same four methods, as forwarders
};

// impl/Windows.Foundation.Collections.1.h
template <typename T>
struct WINRT_IMPL_EMPTY_BASES IVectorView :
    Windows::Foundation::IInspectable,
    impl::direct_Windows_Foundation_Collections_IVectorView<T>,
    impl::require_Windows_Foundation_Collections_IIterable<T>
{
    // constructors, begin(), end()
};
```

Being templates, generic mixins are still compiled only for the element types that a program uses.

### Iteration: `begin()` and `end()`

**Before.** `consume_Windows_Foundation_Collections_IIterable<D, T>` declared `begin()` and `end()`, which passed
`static_cast<D const&>(*this)` to `impl::get_begin_iterator` and `impl::get_end_iterator`. Those return an index-based
`fast_iterator` when `D` has `GetAt` (a vector, a vector view, or a class implementing one), and an `IIterator<T>` from
`First()` otherwise. Since `D` was the type that requires the iterable, the most specific iterator was chosen.

**After.** The mixins don't know `D`, so `begin()` and `end()` are written into every interface, class, and composable
`XxxT<D>` that requires an iterable (`IIterable<T>` or `IBindableIterable`) other than through its default interface,
with that type in place of `D`. A fast ABI class also gets them when its default interface requires the iterable, as it
did when it listed that iterable among its required interfaces, since the class can have `GetAt` from another interface.
Their bodies call `GetAt()` or `First()`, which the namespace header defines after the type, so they must only be
compiled when they're called. In class templates (generic interfaces and `XxxT<D>`), they are ordinary members, which
are only compiled when called anyway:

```cpp
// impl/Windows.Foundation.Collections.1.h, in IVectorView<T>
auto begin() const { return impl::get_begin_iterator(static_cast<IVectorView const&>(*this)); }
auto end() const { return impl::get_end_iterator(static_cast<IVectorView const&>(*this)); }
```

In other types (runtime classes and non-generic interfaces), they are member templates whose parameter defaults to the
type, which delays compiling their bodies the same way:

```cpp
// impl/Windows.Data.Json.2.h, in JsonArray
template <typename D = JsonArray> auto begin() const { return impl::get_begin_iterator(static_cast<D const&>(*this)); }
template <typename D = JsonArray> auto end() const { return impl::get_end_iterator(static_cast<D const&>(*this)); }
```

A type's own `begin()` and `end()` hide those of its bases, so a range-based `for` picks the same iterator as before. A
type doesn't declare the one that has the name of its class: a class can't have such a member (one inherited from
`consume_t` was hidden by the class's name), and in `XxxT<D>`, it would hide the class from the constructors.

### Async `get()`, `wait_for()`, and other members cppwinrt adds

cppwinrt adds members to some interfaces from code in `strings/`, rather than from metadata. Those followed the CRTP
pattern too, and now come in a `direct_X` and a `require_X` version. Before, in `base_coroutine_foundation.h`:

```cpp
template <typename D, typename TResult>
auto consume_Windows_Foundation_IAsyncOperation<D, TResult>::get() const
{
    return impl::wait_get(static_cast<Windows::Foundation::IAsyncOperation<TResult> const&>(static_cast<D const&>(*this)));
}
```

After:

```cpp
template <typename TResult>
auto direct_Windows_Foundation_IAsyncOperation<TResult>::get() const
{
    return impl::wait_get(static_cast<Windows::Foundation::IAsyncOperation<TResult> const&>(*this));
}
template <typename TResult>
auto require_Windows_Foundation_IAsyncOperation<TResult>::get() const
{
    return impl::wait_get(static_cast<Windows::Foundation::IAsyncOperation<TResult> const&>(*this));
}
```

In `direct_X`, the cast is to the object itself; in `require_X`, it calls `operator X()`, which queries for the
interface, as the cast through `D` did before. The same applies to:

- `get_unchecked()` and `wait_for()` of the four `IAsync*` interfaces, in `base_coroutine_foundation.h`;
- `IMap`/`IMapView` `TryLookup` and `TryRemove`, which reach the ABI through the object's own pointer in `direct_X` and
  through the queried temporary's in `require_X`, where the consume templates' members used the `WINRT_IMPL_SHIM` macro,
  which cast through `D`;
- `IBuffer::data()` and `IMemoryBufferReference::data()`, which reinterpret the object as `IUnknown` to query for the
  byte access interface.

The iterator operators of `IIterator<T>` and `IBindableIterator` set the iterator itself to null when it reaches the end,
so they are only members of `direct_X`, which only the iterator interface derives from. Those of `IIterator<T>` cast to
`IIterator<T>&` instead of `D&`; those of `IBindableIterator` are defined in `base_xaml_typename.h`, where
`IBindableIterator` is complete.

### Composable implementation types

**Before.** An implementation type that derives from a composable class, such as `struct MyButton : ButtonT<MyButton>`,
is a COM object of its own that aggregates an instance of the XAML class. `ButtonT`'s constructor asks the `Button`
factory for this *inner* object, which `root_implements_composing_outer` keeps in `m_inner`. `MyButton` has the class's
members, but no `m_ptr`: its calls must go to `m_inner`. `ButtonT<D>` provided the members with the same CRTP
templates, instantiated for `D`, the implementation type:

```cpp
// Windows.UI.Xaml.Controls.h
template <typename D, typename... Interfaces>
struct ButtonT :
    implements<D, IContentControlOverrides, IControlOverrides, /* 7 more overridable interfaces */, composing, Interfaces...>,
    impl::require<D, IButton, IButtonWithFlyout, Primitives::IButtonBase, /* 26 more */, IDependencyObject, IDependencyObject2>,
    protected impl::require<D, IControlProtected, IFrameworkElementProtected7>,
    impl::base<D, Button, Primitives::ButtonBase, ContentControl, Control, FrameworkElement, UIElement, DependencyObject>,
    IContentControlOverridesT<D>, IControlOverridesT<D>, /* 7 more */
{
    using composable = Button;
    friend impl::produce<D, IContentControlOverrides>;
    friend impl::consume_t<D, IControlProtected>;
    friend impl::require_one<D, IControlProtected>;
    // ... the same for the other overridable and protected interfaces
protected:
    ButtonT()
    {
        impl::call_factory<Button, IButtonFactory>([&](IButtonFactory const& f) { [[maybe_unused]] auto winrt_impl_discarded = f.CreateInstance(*this, this->m_inner); });
    }
};
```

With `D` being `MyButton`, `consume_general` queries the implementation type, which `root_implements_composing_outer`
routes to `m_inner`:

```cpp
// base_implements.h
template <>
struct WINRT_IMPL_EMPTY_BASES root_implements_composing_outer<true>
{
    template <typename Qi>
    auto try_as() const noexcept
    {
        return m_inner.try_as<Qi>();
    }
    // ... try_as_with_reason, used by consume_general, likewise queries m_inner
protected:
    static constexpr bool is_composing = true;
    Windows::Foundation::IInspectable m_inner;
};
```

`IXxxOverridesT<D>` holds the default implementations of the overridable methods, which call the base class's
implementation in the inner object; `MyButton::OnApplyTemplate` can call `ButtonT<MyButton>::OnApplyTemplate()`:

```cpp
template <typename D> auto IContentControlOverridesT<D>::OnContentChanged(IInspectable const& oldContent, IInspectable const& newContent) const
{
    return shim().template try_as<IContentControlOverrides>().OnContentChanged(oldContent, newContent);
}
```

The protected interfaces are protected bases, so only `MyButton` can call them; the friend declarations let the consume
templates cast to `D` through them.

**Shortcomings.** Every implementation type instantiates the whole set again. A `Button`-derived type instantiates
`require_one` and `consume_X` for 30 public and 2 protected interfaces, 7 `base_one`, and 9 `IXxxOverridesT`: about 80
class template specializations per custom control, in every TU that includes the control's definition.

**After.** A composable class's mixins are gathered into one named, non-template aggregate, generated once with the
class:

```cpp
// Windows.UI.Xaml.Controls.h
struct WINRT_IMPL_EMPTY_BASES composable_Windows_UI_Xaml_Controls_Button :
    require_Windows_UI_Xaml_Controls_IButton,           // the 30 public interfaces, including the class's default interface
    require_Windows_UI_Xaml_Controls_IButtonWithFlyout,
    /* ... */
    require_Windows_UI_Xaml_IDependencyObject2,
    base_Windows_UI_Xaml_Controls_Button,               // conversions to the class and its 6 base classes
    /* ... */
    base_Windows_UI_Xaml_DependencyObject,
    overrides_Windows_UI_Xaml_Controls_IContentControlOverrides,  // default implementations of the 9 overridable interfaces
    /* ... */
    protected require_Windows_UI_Xaml_Controls_IControlProtected, // the 2 protected interfaces
    protected require_Windows_UI_Xaml_IFrameworkElementProtected7
{
};

template <typename D, typename... Interfaces>
struct ButtonT :
    implements<D, impl::composing_mixins<impl::composable_Windows_UI_Xaml_Controls_Button>,
        IContentControlOverrides, IControlOverrides, /* 7 more */, composing, Interfaces...>
{
    using composable = Button;
    friend impl::produce<D, IContentControlOverrides>;
    // ... for the other overridable interfaces; none for the protected interfaces
protected:
    ButtonT()
    {
        // unchanged
    }
};
```

`impl::composing_mixins<M>` is a marker in the `implements` list, like `composing`. `root_implements` finds it, and its
composing base derives from `M`:

```cpp
// base_implements.h
template <typename Mixins>
struct WINRT_IMPL_EMPTY_BASES root_implements_composing_outer<true, Mixins> : root_implements_composing_outer<true, void>, Mixins
{
};
```

`root_implements_composing_outer<true, void>` is the former `<true>` specialization, whose only member is `m_inner`. `M`
is an empty base at the same address, so the mixins' `*(void* const*)this` reads `m_inner`, and the forwarders query
the inner object, as before. `overrides_X` replaces `IXxxOverridesT<D>`, with forwarders that call the inner object's
implementation, through `overrides_X`'s own private `winrt_impl_as()`, and it names its interface, as
`IXxxOverridesT<D>` did, so that `ButtonT<D>::IFrameworkElementOverrides` still names `IFrameworkElementOverrides`:

```cpp
// impl/Windows.UI.Xaml.Controls.0.h
struct overrides_Windows_UI_Xaml_Controls_IContentControlOverrides
{
    using IContentControlOverrides = winrt::Windows::UI::Xaml::Controls::IContentControlOverrides;
    auto OnContentChanged(winrt::Windows::Foundation::IInspectable const& oldContent, winrt::Windows::Foundation::IInspectable const& newContent) const;
    // ... the interface's other methods
private:
    winrt::Windows::UI::Xaml::Controls::IContentControlOverrides winrt_impl_as() const;
};

// Windows.UI.Xaml.Controls.h
inline auto overrides_Windows_UI_Xaml_Controls_IContentControlOverrides::OnContentChanged(
    IInspectable const& oldContent, IInspectable const& newContent) const
{
    return this->winrt_impl_as().direct_Windows_UI_Xaml_Controls_IContentControlOverrides::OnContentChanged(oldContent, newContent);
}
```

An implementation type can list a nested implements type in `XxxT<D, I...>`, such as `ButtonT<D, Common>`, where
`Common` derives from `implements<Common, ..., composing>`. Its `implements` then gets its root, and so `m_inner`, from
`Common`, whose composing outer doesn't have the class's mixins, so it derives from `composing_nested<Common, M>`
instead, which adds `composing_inner_mixins<M, ...>`: `M` over a reference of its own to the inner object, which
`XxxT<D>`'s constructors set with `impl::copy_composing_inner(*this, this->m_inner)` once they've created the inner
object. It's a reference rather than a copy of the pointer, so that the mixins can't reach a released object if code
resets `m_inner`, which cppwinrt never does. If the nested type is itself an implementation type that composes another
class through a nested type of its own, each constructor gives the mixins of its layer and of the layers below it the
inner object that it created, so they all reach the one that `m_inner` holds last, as when each layer queried `m_inner`.
Static assertions check that layout too, and the call does nothing for an implementation type without a nested
implements type.

The protected interfaces are protected bases of the aggregate, so derived types can call them and other code can't. No
friend declarations are needed, because the mixins don't cast to `D`. A component type whose base class is outside the
component, such as `MainPage : Page`, passes `impl::composing_mixins<impl::composable_Base>` the same way, instead of
listing the base's interfaces, base classes, and overridable defaults in its generated `_base`, whose constructors call
`copy_composing_inner` as `XxxT<D>`'s do. The `_base` also inherits the constructors of a nested implements type, which
can create the inner object themselves, so `composing_inner_mixins`, which `composing_nested` constructs after the
nested type on every path, gives the mixins the inner object if the nested type's constructor has created it. If the
base class has interfaces that feature staging always disables (`[feature]` with `AlwaysDisabled`, unless cppwinrt runs
with `-ignore_velocity`), the component doesn't implement or expose them, so its `.g.h` defines its own aggregate
without them, `impl::component_T`, which is named for the type's namespace and name, as `composable_C` is, so that it
can't collide with the component's own types. `IXxxOverridesT<D>` is still generated for source compatibility (see
[Compatibility](#compatibility)), but `XxxT<D>` no longer uses it. Object layout is unchanged, except that an
implementation type that lists a nested implements type holds the mixins' reference to the inner object.

The aggregate needs `WINRT_IMPL_EMPTY_BASES` to keep all of its mixins at offset 0; the composing outer, whose only
empty base is the aggregate, doesn't, but carries it too, on the primary template as well, because MSVC ignores
`__declspec(empty_bases)` on a partial specialization unless the primary template declares it.
[Layout guarantees](#layout-guarantees-and-their-checks) describes the checks for both.

### QueryInterface helpers and error reporting

**Before.** `consume_general` queried with `try_as_with_reason<To, From>` and reported errors with `check_hresult`.
`check_hresult` has a default argument, `slim_source_location::current()` (declared in `base_meta.h`), which in C++20
records the file and line of its caller (and in Debug builds, the function name). Since its caller was
`consume_general`, an error from a projected method, or from the query for a required interface, was reported at a
location in `base.h`, not at the method or in the calling code.

**After.** `base_windows.h` adds non-template helpers for the generated code:

```cpp
inline void check_abi(std::int32_t const result)
{
    check_hresult(result);
}

inline void* try_as_abi(void* const ptr, guid const& id) noexcept; // QueryInterface; null if ptr is null or on failure
inline void* as_abi(void* const ptr, guid const& id);              // QueryInterface; null if ptr is null, throws on failure
```

The existing helpers would work, but they cost much more here, because the generated code calls these from thousands of
non-template inline functions, which are compiled wherever the headers are included, whether or not they are called
(measured in [Helpers: existing vs new](#helpers-existing-vs-new)):

- `check_abi` takes the ABI's `std::int32_t` result and has no default argument. If each method body called
  `check_hresult` instead, every body would build and evaluate its own source location (and convert its result to
  `hresult`). Errors are reported at the location in `check_abi`, in `base.h`, as they were at the one in
  `consume_general`.
- `try_as_abi` and `as_abi` do what `impl::try_as<To>` and `impl::as<To>` do, but take an interface ID and return the
  raw pointer, without the overloads, traits, and result wrappers that those instantiate for every queried interface.

The conversions (`operator X()` and `operator C()`) use `try_as_abi`, and return null if the object doesn't implement
the interface, as `try_as` did. The forwarders call `winrt_impl_as()`, which uses `as_abi`, and so throw the query's
error as `hresult_error`, as `consume_general` did. A forwarder can't call through the conversion instead: on a failed
query, it would call the method on null. Observed with `winrt_throw_hresult_handler`, in a C++20 Debug build, for a
`StringMap`, and for a `StringMap` whose object doesn't implement `IObservableMap<String, String>`, which `StringMap`
requires:

| | master | consume mixins |
|-|-|-|
| `Lookup` of a missing key | `hresult_error` E_BOUNDS, reported in `base.h`, function `consume_general` | `hresult_error` E_BOUNDS, reported in `base.h`, function `check_abi` |
| `MapChanged(handler)`, through the missing interface | `hresult_error` E_NOINTERFACE, reported in `base.h`, function `consume_general` | `hresult_error` E_NOINTERFACE, reported in `base.h`, function `as_abi` |
| `IObservableMap<String, String> m = map;`, the missing interface | null | null |
| `MapChanged(token)`, which is `noexcept`, through the missing interface | `std::terminate` | `std::terminate` |

Release builds report the same files and lines, without function names.

### `WINRT_DIAGNOSTICS`

**Before.** With `WINRT_DIAGNOSTICS` defined, `try_as_with_reason` and the other query helpers counted every query by
the name of the queried interface (`get_diagnostics_info().add_query<To>()`), so an app can see what it queries and how
often.

**After.** The conversions and `winrt_impl_as()` call thin templates on the queried interface, which count it by name and
forward to the non-template helpers:

```cpp
template <typename To>
void* as_abi(void* const ptr, guid const& id)
{
#ifdef WINRT_DIAGNOSTICS
    get_diagnostics_info().add_query<To>();
#endif

    return as_abi(ptr, id);
}
```

`try_as_abi<To>` is the same. The counts are identical to master's, except for the one fewer query of `auto_revoke`
through a required interface. Making these helpers non-template would save 8 MB and 0.6 s of the Blank App PCH, but
diagnostics could then only report interface IDs (see
[QueryInterface helper: template vs non-template](#queryinterface-helper-template-vs-non-template)).

## Alternatives considered

### Synthetic benchmark

To compare designs quickly without changing cppwinrt, a tool extracted the shape of the `Windows.UI.Xaml.Controls.h`
closure (62 namespaces: its classes, interfaces, methods, base classes, and required interfaces) from the generated
projection, and emitted it as a synthetic header in each design, on top of the real `base.h`. Three TUs were measured:
the *header TU* includes only the synthetic header; the *PCH* is that header compiled with `/Yc`; the *usage TU* is
compiled with `/Yu` against the PCH and calls methods, events (with `auto_revoke`), and conversions on 60 classes, with
the same source for every design.

The designs:

- **A**: master's design.
- **A2**: A with `require_one`'s conversion moved into `consume_X<D>`, so there is one class template per pair instead
  of two.
- **B1**: C++23 *deducing this*. `consume_X` becomes a plain struct whose methods are templates on the type of the
  object, `template <typename D> auto M(this D const& self, ...)`, and choose between calling directly and querying
  from `D`. `require<D, I...>` stays, for the conversions.
- **B2**: B1, with the conversions written with deducing this too, which removes `require_one`.
- **C1-C5**: per-class non-template structs, *layered* so that a derived class inherits its base class's structs.
  `C_other_interfaces` has the conversions and forwarders for `C`'s required interfaces. `C_default_interface` has the
  forwarders for `C`'s default interface and `operator C()`, for use by classes derived from `C`:

  ```cpp
  struct BaseType_other_interfaces { /* operator IBaseType2(), forwarders for IBaseType2's methods, ... */ };
  struct BaseType_default_interface : BaseType_other_interfaces { /* operator BaseType(), forwarders for IBaseType's methods */ };
  struct DerivedType_other_interfaces : BaseType_default_interface { /* IDerivedType2 ... */ };
  struct BaseType : /* IBaseType's methods, */ BaseType_other_interfaces { };
  struct DerivedType : /* IDerivedType's methods, */ DerivedType_other_interfaces { };
  ```

  C1 compiles the forwarders eagerly. C2 makes them member templates, compiled only when called, and C3 also the
  interfaces' own methods. In C1-C3 the layers hold the object pointer; C4 makes them empty mixins that read
  `*(void* const*)this`, so a class can derive from its default interface as before. C4e is C4 with the interface
  methods compiled eagerly. C5 and C5e reduce template instantiations further: a non-template query helper, method
  bodies that avoid helper templates, and non-template ABI structs. Spelling interface IDs as literal GUIDs or as named
  constants instead of `guid_v<I>` was tried too.
- **C6, C6e**: flat: one mixin per interface, all sibling bases, the shape of the final design. C6e compiles the
  forwarders only when used (member templates), and C6 also the interface methods.
- **C6n**: C6 with no member templates except `auto_revoke`. This is the final design.

C++latest, Debug, median of 3 runs:

| design | header TU | PCH | usage TU (`/Yu`) |
|-|-|-|-|
| A | 13.4 s | 819 MB | 0.87 s |
| A2 | 12.9 s | 789 MB | 0.81 s |
| B1 | 10.7 s | 720 MB | 0.84 s |
| B2 | 9.7 s | 656 MB | 0.91 s |
| C1-C3 | 9.7-11.8 s | 632-680 MB | 0.28-0.47 s |
| C4 / C4e | 8.9 / 9.6 s | 597 / 557 MB | 0.43 / 0.35 s |

Deducing `this` removes the class template instantiations, but still instantiates every member template for each
calling type when used, and calling code gets no faster. The layered designs were much faster, so later rounds refined
them. C++17, Debug, median of 3 runs:

| design | header TU | PCH | peak memory | usage TU |
|-|-|-|-|-|
| A | 11.2 s | 729 MB | 813 MB | 0.78 s |
| C4 / C4e | 7.4 / 7.9 s | 513 / 470 MB | 545 / 514 MB | 0.41 / 0.33 s |
| C5 / C5e | 7.2 / 7.2 s | 505 / 454 MB | 533 / 490 MB | 0.35 / 0.31 s |
| C6 / C6e | 7.3 / 7.4 s | 515 / 463 MB | 547 / 499 MB | 0.36 / 0.32 s |
| **C6n** | 7.4 s | **440 MB** | **476 MB** | **0.30 s** |

Compiling bodies only when used did not pay off. C6 is no faster than C6n, its PCH is 17% larger, and calling code is
slower, because the PCH stores the templates and every TU that calls them instantiates them again. Literal GUIDs or
named constants instead of `guid_v<I>` gave no gain.

### Collision semantics

The layered designs (C4, C5, C5e) silently picked one candidate in 8 to 11 of the 12 same-signature placements of the
conformance suite: a member declared in a more derived layer hides a base layer's member with the same signature, even
through using-declarations. C6e did so in 4, because its non-template interface methods beat its template forwarders.
C6 and C6n reject all 12, like master. C6n was chosen: it preserves the semantics, and has the smallest PCH and peak
memory.

### Implementation-type options

| option | outcome |
|-|-|
| keep a non-owning pointer to the inner object in every implementation type | rejected: changes object layout |
| I0: keep the CRTP consume templates only for `XxxT<D>` | consumers pay about +19% header time to parse both designs |
| I1: the mixins listed in `implements<>`, overlaid on `m_inner` | layout unchanged; long `implements<>` type names, +29% authoring `.obj` size |
| I1t / I1o: mixins looked up by class through a trait; overridable defaults as `overrides_X` mixins | shorter names; the protected interfaces hidden behind a trait |
| **I1n**: one named aggregate `composable_C` per composable class | short, readable names in diagnostics; no per-class template instantiation |

Synthetic, C++17 Debug: header TU A 11.9 s, I0 9.8 s, I1o 8.3 s; I1n vs I1o: header 8.19 vs 8.31 s, PCH 494 vs 501 MB.

### Mixin scope

Emitting mixins only for the interfaces the closure actually requires (not knowable when generating one namespace):
header 7.6 s, PCH 440 MB. The metadata rules of [Which interfaces get mixins](#which-interfaces-get-mixins): 8.0 s,
453 MB. A `require_X` for every interface: 9.2 s, 491 MB.

### QueryInterface helper: template vs non-template

On the real projection, with the query helpers called three ways (4,991 call sites: 2,333 `winrt_impl_as()`, 2,284
conversions to required interfaces, and 374 to base classes), C++17, Debug, median of 3:

| | Controls.h PCH | Blank App PCH: time / size / peak memory |
|-|-|-|
| non-template `impl::as_abi(p, impl::guid_v<X>)`, diagnostics keyed by IID | 604.3 MB | 18.25 s / 761.9 MB / 859 MB |
| **`impl::as_abi<X>(p, impl::guid_v<X>)`**, diagnostics keyed by name | **615.6 MB** | **18.86 s / 769.9 MB / 869 MB** |
| `impl::as_abi<X>(p)` with `guid_of<X>()` inside | 626.4 MB | 19.06 s / 782.6 MB / 883 MB |

The Blank App PCH instantiates `as_abi<X>` for 1,486 interfaces and `try_as_abi<X>` for 1,783 interfaces and classes.

### Helpers: existing vs new

The generated code could use the existing helpers instead of `as_abi`, `try_as_abi`, and `check_abi`: query in
`winrt_impl_as()` with `IUnknown::try_as_with_reason` and `check_hresult`, as `consume_general` did, and check each
method's result with `check_hresult`. Measured on the real projection with MSVC 14.52, Debug, median of 3; each
alternative was measured in the same session as consume mixins, and is shown as the difference from it:

| | Blank App PCH, C++17: time / size / peak memory | Blank App PCH, C++20: time / size / peak memory |
|-|-|-|
| master | 24.4 s / 1,081 MB / 1,196 MB | 26.0 s / 1,150 MB / 1,269 MB |
| **consume mixins** | **18.9 s / 770 MB / 869 MB** | **20.7 s / 838 MB / 938 MB** |
| `try_as_with_reason` and `check_hresult` in `winrt_impl_as()` | +3.4 s / +79 MB / +109 MB | +3.7 s / +87 MB / +118 MB |
| `check_hresult` in each method body | +0.35 s / +3 MB / +1 MB | +0.85 s / +11 MB / within 5 MB |

`try_as_with_reason` would give back 60-70% of the time saved and a quarter of the size. Almost none of that is the
query itself: MSVC's `/d1reportTime` attributes 3.1 of the 3.4 s to templates instantiated for each of the 1,484
interfaces: the member `IUnknown::try_as_with_reason<X>`, which only forwards (1.2 s), the free function it calls,
chosen by `enable_if` (0.75 s), `is_com_interface<X>` and the traits it combines with `std::disjunction` (0.7 s),
`guid_of<X>` and `default_interface<X>` (0.3 s), and `wrap_as_result<X>` (0.1 s). They serve the general case, where
the queried type may be a value type to unbox, a classic COM interface to return in a `com_ptr`, or an implementation
type. `winrt_impl_as()` knows that `X` is a projected interface, whose IID is `guid_v<X>`, and constructs `X` itself, so
the only template it instantiates is `as_abi<X>`, whose body doesn't use `X` outside `WINRT_DIAGNOSTICS`; the helper
templates cost 0.6 s and 8 MB in all (see
[QueryInterface helper: template vs non-template](#queryinterface-helper-template-vs-non-template)). With the member
doing the query itself, without the free function and its `enable_if` (a change to `base.h`), `try_as_with_reason`
would still add 2.1 s, 34 MB, and 37 MB of peak memory in C++17.

`check_hresult` in each method body would cost 0.35 s and 3 MB in C++17, and 0.85 s and 11 MB in C++20, where its
default argument `slim_source_location::current()` is a `consteval` call of the source location intrinsics, evaluated
anew at each of the 6,211 call sites in the Blank App PCH. That is 6% (C++17) and 16% (C++20) of the time saved, and 1%
and 3.5% of the size saved. In exchange, errors would be reported at the failing method's line in its namespace header
(and in Debug builds, with its name) rather than in `base.h`, where master reports them too (see
[QueryInterface helpers and error reporting](#queryinterface-helpers-and-error-reporting)).

### Forwarders: shared query vs inline query

`require_X` and `overrides_X` query for `X` in one private member, `winrt_impl_as()`, which their forwarders call. The
query could instead be written into each forwarder:

```cpp
inline auto require_Windows_UI_Xaml_IDependencyObject2::RegisterPropertyChangedCallback(
    DependencyProperty const& dp, DependencyPropertyChangedCallback const& callback) const
{
    return IDependencyObject2{ impl::as_abi<IDependencyObject2>(*(void* const*)this, impl::guid_v<IDependencyObject2>), take_ownership_from_abi }
        .direct_Windows_UI_Xaml_IDependencyObject2::RegisterPropertyChangedCallback(dp, callback);
}
```

The two build alike, because what they instantiate is per interface either way. Measured with MSVC 14.52, median of 3,
in one session:

| | query in each forwarder | **`winrt_impl_as()`** |
|-|-|-|
| generated files | 63.1 MB | **62.1 MB** |
| Blank App PCH, Debug, C++17: time / size / peak memory | 18.91 s / 771.7 MB / 870 MB | **18.86 s / 769.9 MB / 869 MB** |
| Blank App PCH, Debug, C++20 | 20.85 s / 840.0 MB / 939 MB | **20.66 s / 838.3 MB / 938 MB** |
| code-behind / 10 mixed custom controls (`/Yu`), Debug, C++17: `.obj` | 2,239 / 5,922 KB | **2,254 / 5,935 KB** |
| Blank App PCH, Release (`/O2 /GL`), C++17: time / size / `pch.obj` | 17.79 s / 758.9 MB / 101.8 MB | **17.80 s / 757.1 MB / 102.8 MB** |
| linked exe's code (`.text`), Release, with / without LTCG | 103,310 / 107,966 bytes | **104,382 / 107,966 bytes** |

At `/O2`, each forwarder compiles to the same instructions either way, with `winrt_impl_as()` inlined; in Debug builds,
it is a call. With LTCG, the link-time inliner makes different choices with the extra level, which added 1% to the code
of the release link test (see [Measurement setup](#measurement-setup)); linked without LTCG, the code is identical.

## Results

### Measurement setup

**Projection.** `cppwinrt -in local`, which reads the Windows metadata installed with the operating system
(`%windir%\System32\WinMetadata`, here Windows 11 build 26200), generated by the `cppwinrt.exe` of each design. The
XAML measured is UWP XAML (`Windows.UI.Xaml`).

**Toolchain and machine.** MSVC 14.51.36231 (VS 2026) and clang-cl 22.1.3 (the VS component), on an AMD EPYC with 16
logical processors and 64 GB.

**Compiler options.** Debug: `/c /nologo /std:c++17 /permissive- /EHsc /bigobj /Od /MDd /D_DEBUG`. Release:
`/O2 /Oi /GL /Gy /MD /DNDEBUG` in place of `/Od /MDd /D_DEBUG`. clang-cl: the Debug options without `/permissive-` and
`/bigobj`. Modules: `/std:c++latest`.

**Translation units.**

| name | source | compiled with |
|-|-|-|
| `Windows.UI.Xaml.Controls.h` TU | `#include <winrt/Windows.UI.Xaml.Controls.h>` | no PCH |
| PCH of `Windows.UI.Xaml.Controls.h` | a header containing only that include | `/Yc` |
| Blank App PCH | the `pch.h` below | `/Yc` |
| code-behind TU | 114 lines of typical XAML code-behind: builds a form from 11 controls (`StackPanel`, `TextBlock`, `TextBox`, `ToggleSwitch`, `Slider`, `ComboBox`, `ListView`, `Button`, `ContentDialog`, `Grid`, `ScrollViewer`) with property setters, a binding, event handlers (one with `auto_revoke`), collections and iteration, attached properties, and an async completion handler, then navigates a `Frame` | `/Yu` of the Blank App PCH |
| 1 custom control | `struct MyButton : ButtonT<MyButton>`: a constructor that calls 7 inherited members (including a protected one and an event), overrides of `MeasureOverride` and `OnApplyTemplate` that call the base implementations, and `make<MyButton>()` | `/Yu` |
| 10 mixed custom controls | ten such types deriving from `Page`, `UserControl`, `Control`, `ContentControl`, `Button`, `ListView`, `GridView`, `Panel`, `Grid`, and `StackPanel`, each calling members of its base classes | `/Yu` |
| 10 `Button`-derived controls | ten such types deriving from `Button` | `/Yu` |

The Blank App PCH's `pch.h`:

```cpp
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.ApplicationModel.Activation.h>
#include <winrt/Windows.UI.Xaml.h>
#include <winrt/Windows.UI.Xaml.Controls.h>
#include <winrt/Windows.UI.Xaml.Controls.Primitives.h>
#include <winrt/Windows.UI.Xaml.Data.h>
#include <winrt/Windows.UI.Xaml.Interop.h>
#include <winrt/Windows.UI.Xaml.Markup.h>
#include <winrt/Windows.UI.Xaml.Navigation.h>
```

These are the `winrt/` includes of the template's `pch.h`
(`vsix/ProjectTemplates/VC/Windows Universal/BlankApp/pch.h`). The template's `pch.h` also includes `windows.h`,
`unknwn.h`, `restrictederrorinfo.h`, and `hstring.h`, which were left out because they don't depend on the projection.
Measured together in one session, they add 1.0-1.4 s, 20-24 MB, and 22-41 MB of peak memory to both designs. With the
complete template `pch.h`: master 24.5 s, 1,153 MB, 1,270 MB peak; consume mixins 19.0 s, 818 MB, 917 MB peak
(-22% / -29% / -28%).

**Release link.** A `main.cpp` that references everything, the code-behind TU (which here also includes
`winrt/Windows.UI.Xaml.Media.h`, where a constructor it calls is defined), and the 20 custom controls (the 10 mixed and
the 10 `Button`-derived), compiled with `/Yu`, linked with `/LTCG /OPT:REF /OPT:ICF`.

**Modules.** The import closure of the ten Blank App namespaces: 67 modules (35 with declarations, including the cycle
modules for `Windows.UI.Xaml` and `Windows.ApplicationModel`, and 32 re-export stubs), compiled one at a time in
dependency order. The consumer TUs replace `#include "pch.h"` with `import std;`, imports of the ten modules, and
`import winrt.Windows.UI;`.

**Metrics.**

- *Time*: wall-clock time of the compiler process, median of 3 runs unless noted.
- *Size*: bytes written: the `.pch` (or `.ifc` for modules), and the `.obj` where noted.
- *Peak memory*: the peak commit charge (private bytes) of the compiler process, the highest of the runs. clang-cl
  builds a PCH in a child process, so for clang PCH builds it is the peak of the child process, measured with a job
  object.
- *`/d1reportTime`*: MSVC's front-end timing report. *Exclusive time* excludes nested work.

### MSVC, Debug (`/Od /MDd`), C++17

| | master | consume mixins | change |
|-|-|-|-|
| `Windows.UI.Xaml.Controls.h` TU | 17.5 s, 991 MB peak | 12.9 s, 696 MB peak | -26% / -30% |
| PCH of `Windows.UI.Xaml.Controls.h` | 17.4 s, 906 MB, 1,022 MB peak | 13.1 s, 631 MB, 723 MB peak | -25% / -30% / -29% |
| Blank App PCH | 22.4 s, 1,130 MB, 1,229 MB peak | 17.8 s, 798 MB, 895 MB peak | -20% / -29% / -27% |
| code-behind TU (`/Yu`) | 0.92 s, 2.5 MB `.obj` | 0.75 s, 2.2 MB | -18% |
| 1 custom control (`/Yu`) | 0.54 s | 0.41 s | -24% |
| 10 mixed / 10 `Button`-derived controls (`/Yu`) | 1.79 / 1.77 s, 7.8 / 8.6 MB | 1.17 / 1.12 s, 5.8 / 6.2 MB | -35% / -37% |
| `/Yu` peak memory (maps the PCH) | 1.1 GB | 0.8 GB | -29% |

#### Smaller and non-XAML headers

TUs and PCHs of other headers, measured like those of `Windows.UI.Xaml.Controls.h`; median of 7 runs (3 for the last
row), with master and consume mixins alternated run by run:

| headers | TU | PCH | PCH size | PCH peak memory |
|-|-|-|-|-|
| `Windows.Foundation.h` and `Windows.Foundation.Collections.h` | 3.82 → 3.83 s (0%) | 3.88 → 3.93 s (+1%) | 173.8 → 171.2 MB (-1.5%) | 209 → 201 MB |
| `Windows.Storage.h` | 2.64 → 2.50 s (-5%) | 2.80 → 2.56 s (-9%) | 143.8 → 133.8 MB (-7%) | 169 → 154 MB |
| `Windows.ApplicationModel.h` | 2.58 → 2.45 s (-5%) | 2.64 → 2.56 s (-3%) | 148.8 → 137.4 MB (-8%) | 173 → 162 MB |
| the 62 headers of the `winrt.Windows.ApplicationModel` module | 16.80 → 15.39 s (-8%) | 17.26 → 15.67 s (-9%) | 750.2 → 641.2 MB (-15%) | 832 → 715 MB (-14%) |

A namespace header has the definitions of its own namespace only, and just the declarations (`impl/<ns>.2.h`) of the
namespaces it depends on, so `Windows.Storage.h` and `Windows.ApplicationModel.h` on their own are small.
`Windows.Foundation.h` and `Windows.Foundation.Collections.h` take longer because they also define cppwinrt's coroutine
support and its collection implementations (`single_threaded_vector` and others), which this change doesn't affect.

The `winrt.Windows.ApplicationModel` module of [C++20 modules](#c20-modules) is not one namespace: it is a cycle of 62
namespaces that depend on one another (`ApplicationModel`, `Storage`, `System`, `Networking`, `Devices`,
`UI.Composition`, `Web`, and others), which a module has to compile together. The last row includes the same 62 headers.
Large non-XAML closures gain too, but less than XAML (-25% time and -30% PCH for `Windows.UI.Xaml.Controls.h`): most of
the savings come from deep hierarchies of unsealed classes with many interfaces each, which XAML has and these
namespaces mostly don't.

### MSVC, Release (`/O2 /Oi /GL /Gy /MD`), C++17

The Blank App PCH, the code-behind and 20 custom controls with `/Yu`, and an LTCG link of them:

| | master | consume mixins | change |
|-|-|-|-|
| Blank App PCH | 21.2 s, 1,118 MB, 1,138 MB peak | 16.6 s, 785 MB, 811 MB peak | -22% / -30% / -29% |
| `pch.obj` (LTCG IL) | 134.6 MB | 102.1 MB | -24% |
| code-behind / 10 mixed / 10 `Button`-derived controls (`/Yu`) | 2.01 / 1.59 / 1.56 s | 1.73 / 0.98 / 0.93 s | -14% / -38% / -40% |
| link `/LTCG` | 4.4 s (32.6 s CPU), 519 MB | 3.3 s (23.5 s CPU), 447 MB | -25% |
| linked exe | 868 KB | 513 KB | -41% |

The exe shrinks because with master, every custom control instantiates its own copy of the consume code it calls,
which identical COMDAT folding often cannot merge; the mixins' forwarders are shared.

### C++20 modules

The module closure described in [Measurement setup](#measurement-setup), Debug, `/std:c++latest`, 2 runs:

| | master | consume mixins | change |
|-|-|-|-|
| IFC bytes | 228.8 MB | 176.2 MB | -23% |
| serial build / critical path | 69-70 s / 58-59 s | 62-63 s / 51-52 s | -10% / -12% |
| max peak memory | 1,230 MB | 1,034 MB | -16% |
| `winrt.Windows.UI.Xaml` (14 namespaces) | 24.2 s, 86.3 MB IFC | 19.1 s, 69.7 MB | -21% / -19% |
| `winrt.Windows.ApplicationModel` | 20.5 s, 92.1 MB IFC | 17.7 s, 67.2 MB | -14% / -27% |
| code-behind TU importing the modules | 3.42 s, 310 MB | 2.96 s, 283 MB | -13% |
| 10 `Button`-derived controls importing the modules | 2.52 s, 251 MB | 1.84 s, 219 MB | -27% |

Module object files grow from 7.5 to 10.0 MB, probably because the non-template inline definitions in a module's
purview are compiled into its object file.

### clang-cl 22, Debug, C++17

| | master | consume mixins | change |
|-|-|-|-|
| `Windows.UI.Xaml.Controls.h` TU | 6.45 s, 699 MB | 5.52 s, 442 MB | -14% / -37% |
| PCH of `Windows.UI.Xaml.Controls.h` | 9.0 s, 138 MB, 1,011 MB peak | 7.1 s, 88 MB, 733 MB peak | -20% / -36% / -28% |
| Blank App PCH | 11.0 s, 163 MB, 1,454 MB peak | 9.2 s, 112 MB, 853 MB peak | -17% / -31% / -41% |
| code-behind / 10 mixed / 10 `Button`-derived controls (`/Yu`) | 1.53 / 1.96 / 2.03 s | 1.33 / 1.52 / 1.58 s | -13% / -22% / -22% |

### Windows Terminal

[Windows Terminal](https://github.com/microsoft/terminal) is a large real-world consumer and author of C++/WinRT. Its
solution has 72 C++ projects, besides 6 C# projects and a packaging project. 17 of them use C++/WinRT: they author
runtime classes (105 IDL files) and XAML UI (43 XAML files) on top of `Windows.UI.Xaml` and WinUI 2.8 (the
`Microsoft.UI.Xaml` 2.8.4 package, whose controls are composable classes that derive from `Windows.UI.Xaml` classes),
with C++20, `WINRT_LEAN_AND_MEAN`, and a precompiled header per project. Each of these projects generates its own
projection of the Windows SDK 10.0.26100 contracts, WinUI 2, WebView2, and the Terminal components it references.

**Setup.**

- Terminal at `4447e8ffe`, the `main` branch of microsoft/terminal on 2026-11-16 (built from a fork that was
  identical), which uses the C++/WinRT 3.0.260818.1 package.
- Two local NuGet packages, built from `856eaff7` (master: 3.0.260818.1 plus four commits) and from the consume mixins
  implementation the way `build_nuget.cmd` builds the official package, including its optimized (Release) x86
  `cppwinrt.exe`. The only changes to Terminal are the package version (in `dep/nuget/packages.config`,
  `src/common.nugetversions.props` and `.targets`, and the `packages.config` files of two scratch projects) and a local
  package source in `NuGet.Config`; no source changes.
- `msbuild OpenConsole.slnx /m /p:Configuration=Release /p:Platform=x64` (and `Debug`): the whole solution, as CI
  builds it, with MSBuild's default parallelism (up to 16 projects at a time on this machine, each compiling with
  `/MP`), toolset v145 (MSVC 14.51). Every build started from a clean tree (`git clean` of everything except the
  restored NuGet and vcpkg packages, then `nuget restore`) and ran in a job object, which records the peak commit
  charge of all the build's processes together. 3 Release and 2 Debug builds per variant, alternated.

**Full builds.** Medians; the ranges of master and consume mixins don't overlap for the times or the peak memory of the
build. GB and MB are 2^30 and 2^20 bytes.

| | Release: master | consume mixins | change | Debug: master | consume mixins | change |
|-|-|-|-|-|-|-|
| build time | 931 s | 867 s | -6.9% | 834 s | 768 s | -7.9% |
| CPU time, all processes | 4,777 s | 4,551 s | -4.7% | 3,229 s | 3,091 s | -4.3% |
| peak commit, all processes together | 16.7 GB | 13.7 GB | -18.0% | 17.7 GB | 14.0 GB | -20.9% |
| peak commit of the largest single process | 2.9 GB | 2.8 GB | -1.3% | 2.5 GB | 1.9 GB | -22.1% |
| `.pch` | 27.2 GB | 23.3 GB | -14.3% | 27.8 GB | 23.9 GB | -13.9% |
| `.pdb` | 6.0 GB | 4.8 GB | -20.8% | 7.2 GB | 5.8 GB | -18.9% |
| `.obj` | 2.62 GB | 2.73 GB | +4.2% | 1.47 GB | 1.36 GB | -7.3% |
| `.lib` | 1.30 GB | 1.35 GB | +3.8% | 0.73 GB | 0.69 GB | -5.8% |
| `.iobj` and `.ipdb` (incremental LTCG) | 2.41 GB | 2.27 GB | -5.9% | | | |
| generated projection headers (17 copies) | 1.05 GB | 1.09 GB | +3.9% | 1.05 GB | 1.09 GB | +3.9% |
| DLLs and EXEs | 310 MB | 310 MB | +0.2% | 1,005 MB | 988 MB | -1.7% |
| all build outputs | 41.3 GB | 36.1 GB | -12.5% | 40.6 GB | 35.2 GB | -13.4% |

Much of the build doesn't depend on the projection's headers (the console host, C# projects, LTCG code generation, the
XAML compiler, MIDL), which is why its time improves by 7-8% while the XAML PCH compiles improve by 18% (below). Peak
memory improves more, because the largest compiles, which dominate it when they run in parallel, are the ones that use
the XAML projection.

**PCH compiles per project.** Release; each project's PCH compile rerun alone with the exact command MSBuild ran (from
the CL tracking logs, outputs redirected); median of 3, alternated:

| project | compile time | PCH size | peak memory |
|-|-|-|-|
| `TerminalAppLib` | 41.3 → 34.3 s (-17%) | 1,721 → 1,293 MB (-25%) | 1,965 → 1,482 MB (-25%) |
| `Microsoft.Terminal.Control.Lib` | 34.8 → 29.2 s (-16%) | 1,514 → 1,154 MB (-24%) | 1,739 → 1,312 MB (-25%) |
| `Microsoft.Terminal.Settings.Editor` | 34.2 → 28.7 s (-16%) | 1,483 → 1,127 MB (-24%) | 1,712 → 1,282 MB (-25%) |
| `UnitTests_SettingsModel` | 32.4 → 26.9 s (-17%) | 1,452 → 1,110 MB (-24%) | 1,655 → 1,265 MB (-24%) |
| `LocalTests_TerminalApp` | 32.5 → 27.1 s (-16%) | 1,444 → 1,106 MB (-23%) | 1,645 → 1,260 MB (-23%) |
| `WindowsTerminal` | 30.5 → 25.1 s (-18%) | 1,395 → 1,047 MB (-25%) | 1,595 → 1,204 MB (-25%) |
| `Microsoft.Terminal.Settings.Model.Lib` | 29.5 → 24.3 s (-18%) | 1,354 → 1,004 MB (-26%) | 1,546 → 1,150 MB (-26%) |
| `Microsoft.Terminal.UI` | 28.6 → 23.5 s (-18%) | 1,328 → 982 MB (-26%) | 1,521 → 1,129 MB (-26%) |
| `Microsoft.Terminal.UI.Markdown` | 28.6 → 23.5 s (-18%) | 1,324 → 979 MB (-26%) | 1,517 → 1,130 MB (-26%) |
| `UnitTests_TerminalCore` | 18.6 → 14.6 s (-21%) | 926 → 697 MB (-25%) | 1,077 → 810 MB (-25%) |
| `UnitTests_Control` | 18.1 → 13.8 s (-24%) | 912 → 678 MB (-26%) | 1,061 → 788 MB (-26%) |
| `TerminalSettingsAppAdapterLib` | 17.3 → 13.2 s (-24%) | 888 → 656 MB (-26%) | 1,041 → 763 MB (-27%) |
| `UnitTests_TerminalApp` | 9.8 → 9.4 s (-3%) | 474 → 445 MB (-6%) | 545 → 519 MB (-5%) |
| `WinRTUtils` | 9.4 → 9.0 s (-4%) | 453 → 433 MB (-4%) | 533 → 503 MB (-6%) |
| `TerminalConnection` | 9.2 → 8.9 s (-3%) | 451 → 430 MB (-5%) | 528 → 504 MB (-5%) |
| `TerminalCore` | 7.4 → 7.4 s (+1%) | 362 → 358 MB (-1%) | 425 → 420 MB (-1%) |
| `Host` (console host, no C++/WinRT) | 5.7 → 5.8 s (+1%) | 326 → 326 MB (0%) | 389 → 389 MB (0%) |

The first 12 PCHs contain the XAML projection (directly, or through the headers of Terminal's own XAML components):
together, they compile in 284 s instead of 347 s (-18%) and take 11.6 GB instead of 15.4 GB. C++/WinRT projects without
XAML gain 3-6%, and projects that don't use C++/WinRT are unchanged. Debug gives the same picture: the three largest PCH
compiles are 16-17% faster with 23% less peak memory (`TerminalAppLib`: 47.4 → 39.4 s, 1,746 → 1,321 MB, 2,043 →
1,564 MB peak).

**Object files and binaries.** In Debug, object files, libraries, and every C++/WinRT binary get smaller (DLLs and EXEs
by 0.6-4.9% each; `TerminalApp.dll` 22.6 → 21.9 MB), and so does `pch.obj` (by about 40% for the three largest
projects). In Release, `/GL` object files hold the compiler's intermediate language, and they're 4% larger (+114 MB,
against 3.9 GB less PCH). 48 MB of that is the `pch.obj` of the nine projects that include the XAML headers directly,
which grows by 7-11% each. The Release binaries are the same size overall (+0.2%), but the two most XAML-heavy
DLLs have 1.0-1.2% more code (`.text` +25.6 KB in `TerminalApp.dll` and +32.6 KB in
`Microsoft.Terminal.Settings.Editor.dll`); the other DLLs change by -0.4% to +0.2%. The PDB of `TerminalApp.dll` shows
why. The out-of-line C++/WinRT functions halve: 234 consume template, `consume_general`, `require_one`, and `base_one`
functions with 40.8 KB of code become 157 `direct_X`, `require_X`, `overrides_X`, and `base_C` functions with 19.4 KB.
But the functions that call many projected methods grow, such as `TerminalPage::_PopulateContextMenu` (+1,005 bytes):
the optimizer inlines more of the simpler mixin bodies into their callers.

**Projection generation.** The x86 Release `cppwinrt.exe` of each package, run 10 times alternately on the response
files of `TerminalAppLib`'s build: the platform projection (the Windows SDK, 1,258 files) takes 0.85 s instead of
0.76 s and writes 59.6 MB instead of 57.5 MB; the reference projection (WinUI 2, WebView2, and Terminal's components)
takes 0.34 s instead of 0.45 s. Generation stays about 1.2 s per project, while the project's PCH compile takes 7-41 s.

**Correctness.** Both variants build with no errors and the same 206 warnings (all from C# analyzers). Terminal's unit
tests (`tools/tests.xml`, type `unit`, run with TAEF) give identical results: 6,932 tests pass and 2 are skipped in each
build, including the C++/WinRT tests of `TerminalApp` (51), `TerminalCore` (55), `SettingsModel` (158), and `Control`
(29). The 76 tests of `TerminalApp.LocalTests`, which run in a packaged XAML test host, are blocked in both, because
TAEF couldn't start that host on this machine.

### Windows Terminal with C++20 modules

A prototype of Terminal that consumes the projection as C++20 modules (the `feature/cppwinrt_modulev2_prototype`
branch of [DefaultRyan/terminal](https://github.com/DefaultRyan/terminal), 33 commits on an older `main`) shows what the
change does once the projection is no longer compiled into every project's PCH. A module builder project,
`CppWinRTModule`, generates the projection of the Windows SDK 10.0.22621 contracts, WinUI 2, and WebView2 with
`-modules`, and compiles it once into 323 module interfaces (including `std`). The C++/WinRT projects import those
modules (`CppWinRTConsumeModule`) instead of including the projection in their PCHs, which remain for everything else,
and they build small modules for the Terminal components they use.

**Setup.** As for [Windows Terminal](#windows-terminal), with these differences:

- The branch at `ae2f74570`; its C++/WinRT package (3.0.260520.1) is replaced with the same two local packages.
- One build fix, the same in both variants. The branch's last commit makes `TerminalSettingsAppAdapterLib` and
  `WindowsTerminal` build their own `winrt.Microsoft.Terminal.Core` module, and a command-line build then fails with
  C7684 (*module name 'winrt.Microsoft.Terminal.Core' has an ambiguous resolution to IFC*). On the command line, MSBuild
  turns the solution's build dependencies of those projects on `TerminalCore-lib` into project references
  (`AddSyntheticProjectReferencesForSolutionDependencies`, which isn't set inside Visual Studio), so they also receive
  `TerminalCore-lib`'s IFC of that module. The benchmark uses the two project files of the previous commit
  (`e66ec60e7`), which import the module from `TerminalCore-lib`.
- Packages are restored with the `nuget.exe` (7.6) of Terminal's `main`; the branch's 4.1 can't read `.slnx` files.
- Release only: one warm-up build and then 3 timed builds per variant, alternated.

**Full builds.** Medians; GB and MB are 2^30 and 2^20 bytes:

| | master | consume mixins | change |
|-|-|-|-|
| build time | 982 s | 982 s | +0.1% |
| CPU time, all processes | 5,301 s | 5,198 s | -1.9% |
| peak commit, all processes together | 9.26 GB | 9.11 GB | -1.7% |
| peak commit of the largest single process | 2.79 GB | 2.69 GB | -3.7% |
| `.ifc` | 363 MB | 253 MB | -30.3% |
| `.pch` | 14.46 GB | 14.43 GB | -0.2% |
| `.pdb` | 3.67 GB | 3.38 GB | -7.9% |
| `.obj` | 3.02 GB | 3.02 GB | -0.3% |
| `.lib` | 1.77 GB | 1.78 GB | +0.7% |
| `.iobj` and `.ipdb` (incremental LTCG) | 2.44 GB | 2.33 GB | -4.6% |
| generated projection files | 1.09 GB | 1.13 GB | +3.8% |
| DLLs and EXEs | 310 MB | 310 MB | +0.2% |
| all build outputs | 27.4 GB | 26.9 GB | -1.8% |

The ranges of the build times overlap (969-1,006 s and 953-1,006 s); those of the CPU times (5,272-5,368 s and
5,180-5,229 s) and of the peak memory (9.24-9.28 GB and 9.04-9.13 GB) don't.

**Modules.** As in [C++20 modules](#c20-modules), the modules get smaller: the 323 IFCs of `CppWinRTModule` from 302 to
218 MB (-28%; the median module by 30%, and the 27 modules over 1 MB by 7-48%), and the modules of Terminal's
components, built by the C++/WinRT projects, from 60 to 35 MB (-42%). The largest:

| module | master | consume mixins | change |
|-|-|-|-|
| `winrt.Windows.UI.Xaml` (a cycle of 14 namespaces) | 68.5 MB | 51.8 MB | -24% |
| `winrt.Windows.ApplicationModel` (a cycle of 58 namespaces) | 65.0 MB | 42.6 MB | -34% |
| `winrt.Windows.Media.Audio` | 16.3 MB | 10.1 MB | -38% |
| `winrt.Microsoft.UI.Xaml.Controls` (WinUI 2) | 11.7 MB | 9.1 MB | -22% |
| `winrt.Microsoft.Web.WebView2.Core` | 4.0 MB | 2.4 MB | -41% |
| `std`, `winrt_base`, `winrt_numerics`, and `winrt.Windows.Foundation` | 39.3 MB | 39.3 MB | +0.1% |

The module builder and the largest consumer, each rebuilt alone with its references already built (like Visual Studio's
*Project Only* rebuild), in a job object, median of 3, alternated:

| project | build time | CPU time | peak commit |
|-|-|-|-|
| `CppWinRTModule`: generates the projection and compiles its 323 modules | 98.8 → 91.8 s (-7%) | 290 → 280 s (-3%) | 1,199 → 975 MB (-19%) |
| `TerminalAppLib`: the largest consumer | 108.5 → 104.7 s (-3.5%) | 272 → 258 s (-5%) | 4,999 → 4,761 MB (-5%) |

`TerminalAppLib`'s rebuild also runs the XAML compiler, MIDL, and its projections, and compiles its sources in parallel;
its largest single process peaks at 948 MB instead of 1,020 MB (-7%).

With modules, the projection is compiled once instead of into every project's PCH, so it is a small part of the build:
`CppWinRTModule` compiles it in about 100 s of a 980 s build, and the projects' PCHs no longer contain it. The consume
mixins still make its modules 28% smaller and its rebuild 7% faster with 19% less memory, and they make the PDBs 8%
smaller. But the whole build's CPU time and peak memory improve by only 2%, and its time doesn't change measurably.
`CppWinRTModule`'s object files grow from 323 to 355 MB (+10%), like the module object files of
[C++20 modules](#c20-modules); those of the other projects shrink slightly, so all object files change by -0.3%.

**Correctness.** Both variants build with no errors and the same 181 warnings, none from the compiler (resource
indexing, the XAML compiler, the linker, and packaging). The unit tests give identical results: 6,900 tests pass and 2
are skipped in each build, including the C++/WinRT tests of `TerminalApp` (51), `TerminalCore` (54), `SettingsModel`
(142), and `Control` (29). The 76 tests of `TerminalApp.LocalTests` are blocked in both, as above.

### Runtime

Release (`/O2 /GL`, LTCG), in-process objects, nanoseconds per operation, median of 3 interleaved rounds:

| | master | consume mixins |
|-|-|-|
| default-interface call | 33.0 | 32.9 |
| call through a required interface (query, call, release) | 14.6 | 14.7 |
| generic required-interface call (`IMap::Size`) | 24.8 | 24.1 |
| conversion to a required interface | 10.4 | 10.6 |
| event add and remove through a required interface | 1,796 | 1,787 |
| `auto_revoke` registration through a required interface | 1,886 | 1,858 |
| `auto_revoke` registration through the interface itself | 1,833 | 1,829 |

Forwarded calls compile to fewer instructions (38 instead of 48 at `/O2`). `auto_revoke` through a required interface
makes one fewer `QueryInterface` call (see [Events and auto_revoke](#events-and-auto_revoke)).

### Where the time goes now

`/d1reportTime` of the `Windows.UI.Xaml.Controls.h` TU: 10.8 s of front-end time, compared to 15.3 s with master
(whose breakdown is under [Required interfaces](#required-interfaces-require_oned-i-becomes-require_x)):

| | entries | exclusive time |
|-|-|-|
| class member functions (constructors, statics) | 9,173 | 1.27 s |
| factory helpers for statics and constructors (`call_factory`, ...) | 2,323 | 0.93 s |
| `direct_X` method bodies | 5,071 | 0.82 s |
| `require_X` forwarders | 3,689 | 0.63 s |
| lambdas (closures and their `operator()`) | 4,804 | 0.44 s |
| `as_abi<X>`/`try_as_abi<X>` | 1,920 | 0.04 s |

## Validation

### Test suites

The test executables of CI's matrix (`.github/workflows/ci.yml`), built from clean output directories with msbuild
the way CI builds them (`/t:fast_fwd`, `/t:cppwinrt`, then `/t:test\<name>` for each test), with the 999.999.999.999
build version:

| compiler | platform | configuration | builds | test executables |
|-|-|-|-|-|
| MSVC 14.52 (v145) | x64 | Debug | 12 of 12, no warnings | 10 run; all tests pass except `Security` |
| MSVC 14.52 (v145) | x64 | Release | 12 of 12, no warnings; natvis (both deployments) and `test\nuget\NugetTest.sln` also build | 10 run; all tests pass except `Security` |
| MSVC 14.52 (v145) | x86 | Release | 12 of 12, no warnings | 10 run; all tests pass except `Security` |

The only failing test case, `test_old`'s `Security`, needs a privilege that a non-elevated shell doesn't have, and fails
the same way on master. The NuGet test solution's only warnings are MSBuild's (MSB3277 assembly version conflicts in its
C# component, and one MSB8019). An earlier revision of the implementation also built with no warnings and passed the
same way in x86 Debug and arm64 Release with MSVC 14.51 (arm64 built only, as in CI), and in x64 and x86 Debug with
clang-cl 22.1.3 (11 builds, without `test_cpp20_module`, as in CI).

These tests cover component authoring as well as consumption: `test` builds `test_component` and
`test_component_no_pch`; `test_module_lock_none` builds `test_component_base` and `test_component_derived`, whose
classes derive from `test_component_base`'s composable classes, so their generated bases use `composing_mixins`;
`test_fast` and `test_slow` build the fast ABI component `test_component_fast`; and `test_old` builds the `Component` and
`Composable` components. The NuGet tests build a chain of components and C++20 modules through the NuGet targets.

Tests added in the first stage, which pass with both designs:

- `test_fast` and `test_slow`: the `Composition` test now checks every `QueryInterface` by name (see
  [Fast ABI](#fast-abi)), and uses `REQUIRE` instead of `assert`, which did nothing in Release builds.
- `test_old`: `Composable other bases` calls the members, overridable defaults, protected members, and conversions of
  implementation types whose composable base isn't their first base: one derives from an unrelated class with state and
  virtual functions first, for `BaseT<D>` and for `DerivedT<D>`, and one reaches `BaseT<D>` through a class template.
- `test_old`: `range_for,iterator type` checks which iterator `begin()` returns for the collection and bindable
  interfaces and for classes that have them: an index-based `fast_iterator` over the most derived type that has `GetAt`,
  and the collection's own iterator otherwise (see [Iteration](#iteration-begin-and-end)).
- `test`: `generic_types.cpp` checks the layout of 13 generic interface instantiations.
- `test_component_derived`: `VelocityDerived` derives from `test_component_base.VelocityBase`, whose public,
  overridable, and protected members in a feature block are always disabled, and checks at compile time that it has the
  enabled members and not the disabled ones (see [Composable implementation types](#composable-implementation-types)).

### Fast ABI

With `-fastabi`, a class's exclusive interfaces are called through the extended vtable of its default interface, and
its base classes are reached through the `base_X()` slots of that vtable, both without `QueryInterface`. The generated
code for `test_component_fast` is the same as master's apart from the mixins themselves: the fast default interface's
`direct_X` has the methods of the class's fast interfaces, called through its own vtable, and the fast base declarations
(`operator impl::producer_ref<Base>`, and the base class methods that use it) are generated as before.

A probe ran the scenario of `test_fast`'s `Composition` test (the three-level fast ABI hierarchy `CompositionObject`,
`Visual`, `SpriteVisual`), plus conversions to the base classes, and recorded every `QueryInterface` by name. Master and
consume mixins gave identical traces, under MSVC and clang-cl, both with `-fastabi` and without it:

| | queries |
|-|-|
| `-fastabi` | `IAgileObject` (the factory cache's agility check) and `IClosable` (not exclusive to the class, so not in the fast vtable) |
| without `-fastabi` | the same, plus `Compositor`, `ICompositionObject`, `ICompositionObject2`, `IVisual` (2), `IVisual2`, `Visual` (2), `ISpriteVisual2`, and `CompositionObject`: 12 in all |

The `Composition` tests of `test_fast` and `test_slow` now check these counts for the original scenario.

### Other checks

- All 341 namespace headers compile on their own at `/W4` in C++17 and C++20 with no warnings. With the layout checks,
  one TU including all 341 headers and two composable implementation types (`ButtonT<D>`, `PageT<D>`, created with
  `make`) compiles with MSVC and clang-cl in C++17 and C++20, with no warnings at `/W4`.
- Warnings, using the recipe of #1620 (`/Wall` with its `/wd` list) on #1620's repro, a runtime test, the code-behind and
  authoring TUs, and one TU including all 341 headers: the same 21 warning locations as master on x64 and x86 (17 C4265
  in delegate implementations, 3 C4365 in `base.h`, and 1 C4505 in the runtime test), and `/analyze` identical (no
  analyzer findings). One of them, C4265 on `implements_delegate<AsyncActionCompletedHandler, H>`, is reported for 5
  more instantiations, because `IAsyncAction`'s `get()`, `get_unchecked()`, and `wait_for()` are non-template inline
  functions now, compiled in every TU. clang identical (8,851 locations, almost all `-Wnon-virtual-dtor`, tracked by
  #1620/#1623).
- A runtime test on real objects (collections, `PropertySet`, `ValueSet`, `StringMap`, JSON, `Uri`, streams, async,
  events, iterators, errors, in-process `QueryInterface` counts) produces identical output to master under MSVC and
  clang. With `WINRT_DIAGNOSTICS`, it queries the same 31 interfaces, and the counts by name are identical except for
  the `auto_revoke` case above, and for `IAgileObject` and `IRestrictedErrorInfo`, whose counts vary from run to run
  with master too.
- Windows Terminal (17 C++/WinRT projects that author XAML controls and runtime classes on top of WinUI 2, with C++20
  and `WINRT_LEAN_AND_MEAN`) builds in Release and Debug with no source changes, no errors, and the same warnings as
  with master, and its unit tests give identical results (see [Windows Terminal](#windows-terminal)). So does a
  prototype of Terminal that imports the projection as C++20 modules, in Release (see
  [Windows Terminal with C++20 modules](#windows-terminal-with-c20-modules)).

## Compatibility

- **Public surface.** Projected interfaces and classes have the same members, conversions, and constructors. Member
  function pointers to projected methods still work (the methods are not templates, except the `auto_revoke`
  overloads). `begin()` and `end()` of runtime classes and non-generic interfaces are member templates, so taking their
  address needs an empty template argument list, as in `&JsonArray::begin<>`. The implementation type of a composable
  iterable class named `begin` or `end` doesn't get the member of that name.
- **ABI and layout.** Unchanged: projected objects are one pointer; implementation types keep their size, except that
  one that composes a class and lists a nested implements type holds one more pointer (see
  [Composable implementation types](#composable-implementation-types)).
- **Kept only for source compatibility.** `IXxxOverridesT<D>`, which nothing that cppwinrt generates uses any more,
  `overrides_X`'s alias of its interface, and `composing_nested`, for nested implements types; #1671 tracks removing
  them in 4.0.
- **Internals.** `impl::consume`, `impl::consume_t`, `impl::require`, `impl::require_one`, `impl::base`,
  `impl::base_one`, `impl::consume_general`, `impl::consume_noexcept`, and `impl::consume_noexcept_remove_overload` are
  removed; code that names them (such as `test/old_tests/UnitTests/casts.cpp`) must use the new names.
  `WINRT_IMPL_SHIM`, which cast through `D`, is removed, as is the overload of `impl::try_as_with_reason` that queried
  through `D` for `consume_general`, with the member of the composing outer that it called to query `m_inner`.
- **Behavior.** `auto_revoke` through a required interface makes one fewer `QueryInterface` call.
- **Iterator operators.** `++` and `*` are members of `IIterator<T>` and `IBindableIterator` themselves, through their
  `direct_X`. A class that implements one of them as a non-default interface no longer has them; no class in the
  Windows platform projection does.
- **Implementation types.** Names declared by `implements<>` (`QueryInterface`, `AddRef`, `Release`, `GetIids`, ...)
  now hide same-named projected methods in `XxxT<D>` instead of being ambiguous with them, because the mixins are bases
  of `root_implements`. No composable class in the Windows platform projection has such a method (`Release` exists only
  on sealed classes); a component could.
- **Modules.** Module structure is unchanged. A consumer that names a type from a module it does not import
  (`winrt::Windows::UI::Color` with only the XAML modules imported) happened to compile against the new modules but not
  master's; this is not a supported pattern either way.
- **Fast ABI.** Unchanged. With `-fastabi`, a class's exclusive interfaces are called through the extended vtable of its
  default interface, and its base classes are reached through the `base_X()` slots of that vtable
  (`operator impl::producer_ref<Base>`), both without `QueryInterface`. The fast default interface's `direct_X` has the
  methods of the class's fast interfaces, as `consume_X<D>` did, and the fast base declarations are generated as before.
  See [Validation](#validation).
- **Generated files** are 1.3% larger on disk (62.3 vs 61.5 MB for the Windows projection), mostly forwarder definitions.

## Future work

- **Factory lease for statics and constructors.** Every runtime class static and constructor passes its own lambda to
  `impl::call_factory`, instantiating the factory cache's slow path per method (2,323 helper instantiations and 1,605
  lambda types in the Controls.h TU). A prototype replaces them with a temporary `impl::factory_lease<C, I>` per call
  (`impl::factory_lease<Grid, IGridStatics>().get().GetRow(element)`), holding the cache guard or, for factories that
  are not agile, an owning reference. It saves 2.0 s of the Blank App PCH (-11%) and 1.6 s of the Controls.h TU (-13%),
  but only 20 MB of PCH (-2.6%) and 2.5% peak memory. Runtime is within 1%, with 1-5 more instructions on the fast path
  than today. It touches concurrency-sensitive code and is independent of the consume mixins, so it would be its own
  change.
- **Lazy consume bodies (not promising).** `direct_X` and `require_X` members are non-template inline functions, so their
  bodies are compiled whether or not they are called (about 2 s of the Controls.h TU, including their class
  definitions), whereas master's consume members were only instantiated when called. Making them member templates again
  was measured in the synthetic benchmark (C6 vs C6n): no faster, a 17% larger PCH, and slower calling code. It would
  also be source-breaking for code that takes `&IFoo::Method`.
- **Nested aggregates.** `composable_C` could derive from its base class's aggregate instead of listing every mixin, as
  long as no mixin appears twice.
- **Cheaper `as` and `try_as`.** `IUnknown`'s `as`, `try_as`, and `try_as_with_reason` instantiate several templates
  for each type that a TU queries with them: for `try_as_with_reason`, about 2 ms of MSVC front-end time per type (see
  [Helpers: existing vs new](#helpers-existing-vs-new)). Their bodies are already small, so moving them into
  non-template functions wouldn't recover much; the cost is in the templates that depend on the type (the `enable_if`
  overload sets and the traits they test, `guid_of`, `wrap_as_result`, and the deduced return types). Doing the query
  in the member, without the free function and its `enable_if`, saved 40% of it.
- **Fast ABI events (existing bugs).** For a fast ABI class whose fast ABI base class has an event,
  `write_consume_fast_base_definition` emits `impl::make_event_revoker<D, ...>` in a non-template inline function, where
  `D` is undeclared, so the header doesn't compile. Nor do some uses of an event of a fast ABI class's non-default fast
  interface: on the class, `auto_revoke` can't construct its revoker (C2440), and on a class derived from it, the event
  is ambiguous (C2385). Master has the same code and gives the same errors, and no test has such an event.
