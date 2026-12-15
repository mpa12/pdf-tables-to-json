# Debian package

The native package is named `pdf-tables-to-json`. It installs the native CLI tools
in `/usr/bin` and the README in `/usr/share/doc/pdf-tables-to-json`. PHP bindings
are not included.

## Supported build environment

The packaging workflow builds on **Ubuntu 24.04, amd64**, without Docker.
Treat that as the initial package target, not as a portable package for every
Debian or Ubuntu release. To target Debian 12, build and test separately on
Debian 12: its shared-library package names and versions differ.

The package uses the distribution's Russian and English Tesseract models.
They may produce different OCR results from the pinned `tessdata_best` models
used by the project's Dockerfile.

## Build locally

On the target Debian/Ubuntu system, install build dependencies:

```sh
sudo apt-get update
sudo apt-get install --no-install-recommends -y \
  g++ cmake make pkg-config dpkg-dev \
  libopencv-dev libpoppler-cpp-dev libcairo2-dev nlohmann-json3-dev \
  libtesseract-dev libleptonica-dev tesseract-ocr-rus tesseract-ocr-eng \
  fonts-dejavu-core qpdf

cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure
(cd build && cpack -G DEB)
```

The resulting package is `build/packages/pdf-tables-to-json_0.1.0_amd64.deb`
when building version 0.1.0 on amd64. CPack detects the Debian architecture;
update the version in the root `project(... VERSION ...)` before each release.
A Git tag does not override this version.

CPack uses `dpkg-shlibdeps` to determine linked-library dependencies.
The packaging configuration also declares `qpdf`, fonts, and OCR models,
which cannot be inferred from binary linkage. Installing with `apt`, rather
than only `dpkg -i`, resolves these dependencies from configured repositories.

## Install

```sh
sudo apt install ./pdf-tables-to-json_0.1.0_amd64.deb
process_pdf documents/input.pdf
```

The command example assumes `documents/input.pdf` exists relative to the
current directory. For the PHP bindings, set the binary directory to `/usr/bin`
and create a writable, non-public workspace directory separately.

Install a newer package using the same `apt install ./...deb` command to update.
Remove the installed tools with `sudo apt remove pdf-tables-to-json`.

## GitHub builds and distribution

The **Debian package** workflow runs manually, on `v*` tags, and on pull requests
that change native code or packaging. It builds the tools, runs CTest, packages
them, installs the package, checks that the installed executables exist and
have no missing shared libraries, and uploads a ZIP artifact containing:

- the `.deb` package;
- `SHA256SUMS` for checking download integrity.

The installation check runs on the build runner, which already has development
dependencies. It is not a clean-system installation test. Before publishing,
check installation and PDF processing in a fresh Ubuntu 24.04 VM as well.

To distribute a version:

1. Update `PROJECT_VERSION` in `CMakeLists.txt` and commit the release changes.
2. Create and push a matching tag, for example `v0.1.0`.
3. Download and unpack the workflow artifact from GitHub Actions.
4. Create a GitHub Release for that tag and attach the `.deb` and `SHA256SUMS`.
5. State **Ubuntu 24.04 amd64** in the release description.

Publishing a Release is deliberately manual. Workflow artifacts are temporary
build outputs, not permanent public release storage. Do not commit generated
packages to Git. In a directory containing the downloaded package and checksum
file, run `sha256sum -c SHA256SUMS` to verify integrity.
