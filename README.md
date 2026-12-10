# The C++/WinRT language projection

C++/WinRT is an entirely standard C++ language projection for Windows Runtime (WinRT) APIs, implemented as a header-file-based library, and designed to provide you with first-class access to the modern Windows API. With C++/WinRT, you can author and consume Windows Runtime APIs using any standards-compliant C++17 compiler.

* Documentation: https://aka.ms/cppwinrt
* NuGet package: http://aka.ms/cppwinrt/nuget
* Visual Studio extension: http://aka.ms/cppwinrt/vsix
* Wikipedia: https://en.wikipedia.org/wiki/C++/WinRT

## Projecting selected types

Place `cppwinrt_types.txt` beside your `.vcxproj` to limit the platform and
reference projections. List fully qualified type names or namespace prefixes,
one per line:

```text
Windows.Foundation.Uri
Windows.Storage.Streams.InMemoryRandomAccessStream
```

The projection includes each selected type and the transitive closure of its
base classes, implemented and required interfaces, factory interfaces, method
signatures, generic arguments, and struct fields. Other types in the same
namespace are omitted. Namespace helpers retain the types needed for boxing,
formatting, coroutines, collections, and XAML support. An empty file selects no
types. Component implementation templates continue to be generated for the
project's authored types.

MSBuild tracks the file as a projection input. Editing, adding, or removing it
reruns projection generation. Set `CppWinRTTypesFile` to use another path.
Without a type-list file, the complete projection is generated.

From the command line, use:

```console
cppwinrt.exe -in sdk -include_file cppwinrt_types.txt -out Generated
```

`-include` and its `-filter` alias accept prefixes directly. `-include_file`
reads one prefix per line, ignoring blank lines and surrounding whitespace.
A top-level response file can contain `-include_file "path with spaces.txt"`.
Include files contain only type prefixes; options and nested response files
are rejected.

`-exclude` refines the selected roots; dependencies needed by those roots remain
included. With `-component`, `-include` retains its component-template selection
behavior.

# Building C++/WinRT

Don't build C++/WinRT yourself - just download the latest version here: https://aka.ms/cppwinrt/nuget

## Working on the compiler

If you really want to build it yourself, the simplest way to do so is to run the `build_test_all.cmd` script in the root directory. Developers needing to work on the C++/WinRT compiler itself should go through the following steps to arrive at an efficient inner loop:

* Open a dev command prompt pointing at the root of the repo.
* Open the `cppwinrt.sln` solution.
* Choose a configuration (x64, x86, Release, Debug) and build projects as needed.

If you are working on an ARM64 specific issue from an x64 or x86 host, you will need to instead:

* Open the `cppwinrt.sln` solution
* Build the x86 version of the "cppwinrt" project first
* Switch to your preferred configuration and build the test binaries and run them in your test environment

## Comparing Outputs

Comparing the output of the prior release and your current changes will help show the impact of any updates. Starting from
a dev command prompt at the root of the repo _after_ following the above build instructions:

* Run `build_projection.cmd` in the dev command prompt
* Run `build_prior_projection.cmd` in the dev command prompt as well
* Run `prepare_versionless_diffs.cmd` which removes version stamps on both current and prior projection
* Use a directory-level differencing tool to compare `_build\$(arch)\$(flavor)\winrt` and `_reference\$(arch)\$(flavor)\winrt`

## Testing
This repository uses the [Catch2](https://github.com/catchorg/Catch2) testing framework.
- From a Visual Studio command line, you should run `build_tests_all.cmd` to build and run the tests. To Debug the tests, you can debug the associated `_build\$(arch)\$(flavor)\<test>.exe` under the debugger of your choice.
- Optionally, you can install the [Catch2Adapter](https://marketplace.visualstudio.com/items?itemName=JohnnyHendriks.ext01) to run the tests from Visual Studio.

`TestSelectiveProjection` in `test\nuget\NuGetTest.sln` compiles against headers
generated from its checked-in `cppwinrt_types.txt`. It covers factories, generic
dependencies, base classes, and namespace helpers through the C++/WinRT MSBuild
targets. After building the x64 Release `cppwinrt.exe`, run:

```console
msbuild test\nuget\NuGetTest.sln /t:TestSelectiveProjection /p:Configuration=Release,Platform=x64
```