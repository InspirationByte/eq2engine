# Building EQ2 Engine

How to prepare dependencies and generate project files for the engine, the tests and the samples.
Workspace options, configurations and the project structure are described in
[architecture.md](architecture.md).

All commands below are run from the repository root. Project files are generated with premake5,
which is shipped in `utils/` (`utils/premake5.exe` for Windows, `utils/premake5` for Linux).
Use only these binaries: the engine scripts rely on the `usage` / `uses` implementation from
`utils/.premake_modules/usage`, which conflicts with the built-in usages of newer premake5
releases and works differently from them.

## Windows

### Prerequisites

- Visual Studio 2022 with the "Desktop development with C++" workload.
- Windows SDK 10.0.26100 or newer (required by Tracy). The SDK version can be set with the
  `WINSDK_VER` environment variable (for example `10.0.26100.0`); without it the latest
  installed SDK is used.

### Dependencies

```
powershell -ExecutionPolicy Bypass -File utils\windows_dev_prepare.ps1
```

The script downloads SDL2, OpenAL-soft and Slang and unpacks them into `src_dependency/`.
Run it once after cloning and again after the dependency versions in the script change.

`utils/cross_windows_dev_prepare.sh` does the same from a Linux shell (needs `wget` and `unzip`), for
example to prepare a Windows checkout from WSL.

### Generating projects

| Workspace | Command | Solution |
|---|---|---|
| Engine (`Equilibrium2`) | `gen_engine_vcx2022.bat` | `build/Equilibrium2.sln` |
| Tests (`auto_tests`) | `gen_tests_vcx2022.bat` | `build/auto_tests/auto_tests.sln` |
| Sample | `utils\premake5 --file=samples\GPUDriven\premake5.lua vs2022` | `samples/GPUDriven/build/GPUDriven.sln` |

The batch files run `utils\premake5 vs2022` with the corresponding script. Open the solution, select
a configuration and platform `x64` and build. From the command line:

```
msbuild /m /p:Configuration=Release /p:Platform=x64 build\auto_tests\auto_tests.sln
```

### Compiling a single file

A unity build compiles several `.cpp` files as one, so a file can use an include of its neighbour and
break when the files are grouped differently or built without unity (Linux, `BUILD_SINGLE_FILE`). The
unity build is on when the generated project has `<EnableUnitySupport>true</EnableUnitySupport>` in
its `.vcxproj`; the makefiles always compile the files separately. Compile a changed file alone (agents do it once,
before a commit):

```
msbuild <project>.vcxproj /t:ClCompile /p:SelectedFiles=<file> /p:Configuration=Release /p:Platform=x64
```

`<file>` is one path, exactly as in the `ClCompile Include` of the project (relative to the `.vcxproj`,
with backslashes). A list of files or a path that does not match compiles the whole project file by
file, so run the command once per file.

## Linux

### Prerequisites

- clang, make (`build-essential`).
- Meson, ninja and nasm to build dav1d.
- Development packages for SDL2, OpenAL-soft, libXxf86vm and D-Bus (native file dialogs in `egfMan2`). On Ubuntu:

  ```
  sudo apt-get install build-essential meson ninja-build nasm libsdl2-dev libopenal-dev libxxf86vm-dev libdbus-1-dev
  ```

### Dependencies

```
./utils/linux_dev_prepare.sh
```

The script downloads Slang into `src_dependency/slang/` and builds dav1d 1.5.4 from source into
`src_dependency/dav1d/`. SDL2 and OpenAL come from system packages.

### Generating projects

The engine workspace is generated with `./utils/premake5 gmake2`. It builds the engine libraries
and tools, including `egfMan2` (for example `make -C build config=debug_x64 egfMan2`). The tests
workspace:

```
./utils/premake5 --file=premake5-tests.lua gmake2
cd build/auto_tests
make config=release_x64 -j$(nproc)
```

The root `Makefile` is generated in the workspace build directory (`build/` for the engine
workspace, `build/auto_tests/` for tests, `samples/<name>/build/` for samples). Make configuration
names are the lowercase configuration and platform: `debug_x64`, `release_x64`,
`releaseasan_x64`, `profile_x64`, `retail_x64`.

### VS Code

Additionally run the `vscode` action for the same script
(`./utils/premake5 --file=samples/GPUDriven/premake5.lua vscode`), open the folder and press F5.
The generated `.vscode/tasks.json` contains a `Build All (<configuration>|<platform>)` task per
configuration (the first one is the default build task) and a `Build <app> & deps` task per
runnable application. An application task builds its dependencies: make target dependencies on
Linux, MSBuild project references on Windows.

### ARM64

The ARM64 (aarch64) build is a cross build with clang and lld on an x86_64 machine. It needs the root
folder of an ARM64 system with development packages; the Steam Runtime 4 SDK has all of them (glibc
2.41, SDL2, OpenAL, dav1d):

```
IMAGE=registry.gitlab.steamos.cloud/steamrt/steamrt4/sdk/arm64
podman pull --arch arm64 $IMAGE
mkdir -p ~/arm64/sysroot
container=$(podman create --arch arm64 $IMAGE true)
podman export $container | tar -x -C ~/arm64/sysroot usr lib
podman rm $container
```

`ARM64_SYSROOT` adds the `arm64` platform to the generated workspace, next to `x64`:

```
export ARM64_SYSROOT=$HOME/arm64/sysroot
./utils/premake5 gmake2
make -C build config=release_arm64 AR=llvm-ar -j$(nproc)
```

- The tools (`tools` property) and `eqWGPURHI` are not built: there are no ARM64 Slang and Dawn
  libraries in `src_dependency/`. The renderer is `eqNVRHI` (Vulkan).
- `-ffp-contract=off` keeps the math the same as on x64: clang fuses multiply and add on ARM64 by
  default. There is no SSE2 there, the scalar paths of the math library are used.
- With `qemu-user-static` installed the binaries run in the same image:
  `podman run --rm --arch arm64 -v <folder>:/game $IMAGE <command>`.

## Output layout

Everything a workspace generates goes into its `BUILD_DIR` (see [architecture.md](architecture.md)):

| Path | Contents |
|---|---|
| `<BUILD_DIR>/<group>/<project>/` | Project files |
| `<BUILD_DIR>/obj/` | Intermediate files |
| `<BUILD_DIR>/lib/<platform>/<configuration>/` | Engine static libraries |
| `<BUILD_DIR>/thirdpartylib/<platform>/<configuration>/` | Third-party static libraries |
| `<BUILD_DIR>/bin/<platform>/<configuration>/` | Executables and shared libraries |

## Running the tests

The workspace `auto_tests` builds them into `build/auto_tests/bin/x64/<configuration>/`; each is run from that folder:

| Executable | Sources | Checks |
|---|---|---|
| `ds_tests` | `tests/ds/` | Containers, strings, KeyValues |
| `math_tests` | `tests/math/` | `framework/math`, see [framework_math.md](framework_math.md#exact-results-and-simd) |
| `ppmem_tests` | `tests/ppmem/` | PPMem, only in `Debug` (other configurations define `PPMEM_DISABLED`, the tests skip) |
| `scripting_tests` | `tests/scripting/` | ESL |
| `network_tests` | `tests/network/` | Transport, RPC, `BlinkMesh` |
| `physics_tests` | `tests/physics/` | eqPhysics solver scenes |

The Python packages have their own tests, run from `tools/python`. The ones of `eqrpc` against the engine endpoint need the
path of `network_tests` and are skipped without it:

```
EQRPC_NETWORK_TESTS=<bin dir>/network_tests python -m unittest discover -s eqrpc/tests -t .
python -m unittest discover -s blink/tests -t .
```

## Overriding dependency paths

| Environment variable | Default (in `src_dependency/`) |
|---|---|
| `SDL2_DIR` | `SDL2` |
| `OPENAL_DIR` | `openal-soft` |
| `WINSDK_VER` | `latest` |

## Continuous integration

GitHub Actions build the tests workspace (`x64`, `Debug` and `Release`) on pushes and pull
requests to `develop`, then run every test executable listed in the workflow `TESTS` variable
from its output directory. A job fails if any test executable returns a non-zero exit code.
On Linux the tests run with `LD_LIBRARY_PATH` set to the output directory, because `e2Core` is a
shared library and the build does not set an rpath.

- `.github/workflows/msbuild.yml` — Windows, `vs2022`, `build/auto_tests/auto_tests.sln`.
- `.github/workflows/linux_build.yml` — Ubuntu, `gmake2`, `build/auto_tests/Makefile`.

`Debug` is built for `ppmem_tests`.

When adding a test project to `tests/premake5.lua`, add its name to `TESTS` in both workflows.
