# Debian package

**English** · [Русский](../ru/development/packaging.md)

The `pdf-tables-to-json` package installs the CLI tools in `/usr/bin` and the README in `/usr/share/doc/pdf-tables-to-json`.
It does not include the
[PHP binding](https://github.com/mpa12/pdf-tables-to-json-php).

## Supported build environment

The workflow builds and tests separate amd64 packages in **Debian 12** and **Ubuntu 24.04** containers.
Other Debian and Ubuntu releases may use different library names and versions.
Install only the package built for your distribution.

The package uses the distribution's Russian and English Tesseract models.
The workflow runs a smoke test with those models. The full suite checks exact
text and retry counts, so it uses the same pinned `tessdata_best` models as
Docker. `TESSDATA_PREFIX` applies only to that CTest run. The downloaded
models do not replace system files or go into the package.

## Build locally

On the target Debian/Ubuntu system, install build dependencies:

```sh
sudo apt-get update
sudo apt-get install --no-install-recommends -y \
  ca-certificates curl g++ cmake make pkg-config dpkg-dev file libgtest-dev libgmock-dev \
  libopencv-dev libpoppler-cpp-dev libcairo2-dev nlohmann-json3-dev \
  libtesseract-dev libleptonica-dev tesseract-ocr-rus tesseract-ocr-eng \
  fonts-dejavu-core qpdf

cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 2
ctest --test-dir build -R '^pdf_add_text_layer\.CellWorker\.' --no-tests=error --output-on-failure

models=$(mktemp -d)
sh scripts/fetch-ocr-models.sh "$models"
cp /usr/share/tesseract-ocr/5/tessdata/pdf.ttf "$models/"
TESSDATA_PREFIX="$models" ctest --test-dir build --output-on-failure
(cd build && cpack -G DEB)
```

The resulting package is `build/packages/pdf-tables-to-json_0.4.0_amd64.deb`
when building version 0.4.0 on amd64. CPack detects the Debian architecture;
update the version in the root `project(... VERSION ...)` before each release.
A Git tag does not override this version.

CPack uses `dpkg-shlibdeps` to determine linked-library dependencies.
The packaging configuration also declares `qpdf`, fonts, and OCR models,
which cannot be inferred from binary linkage. Installing with `apt`, rather
than only `dpkg -i`, resolves these dependencies from configured repositories.

## Install

Run `apt` from the directory that contains the `.deb` file. Replace `0.4.0` with the version you built. To test the installation, run `pdf_extract_tables` from a directory that contains `documents/input.pdf`.

```sh
sudo apt install ./pdf-tables-to-json_0.4.0_amd64.deb
```

```sh
pdf_extract_tables documents/input.pdf
```

Install a newer package using the same `apt install ./...deb` command to update.
Remove the installed tools with `sudo apt remove pdf-tables-to-json`.

## GitHub builds and distribution

The **Debian package** workflow runs manually, on `v*` tags, and on pull requests
that change native code or packaging. It builds the tools, runs CTest, packages
them, installs the package, checks that the installed executables exist and
have no missing shared libraries, and uploads one ZIP artifact per target:

| Target | Package | Checksum file |
| --- | --- | --- |
| Debian 12 | `pdf-tables-to-json_debian-12_amd64.deb` | `SHA256SUMS-debian-12` |
| Ubuntu 24.04 | `pdf-tables-to-json_ubuntu-24.04_amd64.deb` | `SHA256SUMS` |

Unpack the matching artifact in an empty directory. For Debian 12, run:

```sh
sha256sum -c SHA256SUMS-debian-12 && sudo apt install ./pdf-tables-to-json_debian-12_amd64.deb
```

For Ubuntu 24.04, run:

```sh
sha256sum -c SHA256SUMS && sudo apt install ./pdf-tables-to-json_ubuntu-24.04_amd64.deb
```

The stable filename does not change the version inside the package. Local CPack
builds still use the versioned filename described above.

The installation check runs in the build container, which already has development
dependencies. It is not a clean-system installation test. Before publishing,
check installation and PDF processing on clean installations of both distributions as well.

To distribute a version:

1. Update `PROJECT_VERSION` in `CMakeLists.txt` and commit the release changes.
2. Create and push a matching tag, for example `v0.4.0`.
3. Download and unpack both workflow artifacts from GitHub Actions.
4. Create a GitHub Release for that tag and attach all four files listed above
   as separate assets without renaming them. Do not attach only the ZIP files.
5. State both supported distributions and the amd64 architecture in the release
   description. Mark the intended stable release as latest so the
   [release installer](../getting-started/installation.md#install-the-cli) can download the matching pair.

For a pinned version, use `releases/download/<tag>` instead of
`releases/latest/download` for both downloads, choosing a tag that contains the
stable asset names. Pinning also avoids checksum failures if the latest release
changes between downloads. Checksums check integrity, not publisher identity.
Users update by repeating the installation commands; this is not an APT
repository and does not provide updates through `apt upgrade`.

Publishing a Release is deliberately manual. Workflow artifacts are temporary
build outputs, not permanent public release storage. Do not commit generated
packages to Git.
