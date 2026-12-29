# Installation

**English** · [Русский](../ru/getting-started/installation.md)

[Debian 12](#debian-12-amd64) · [Ubuntu 24.04](#ubuntu-2404-amd64) · [Docker](#docker) · [Build from source](#build-and-runtime-requirements)

## Install the CLI

Run the command for your distribution to install the latest GitHub release. Each command verifies the package’s SHA-256 checksum before installation. On other systems, see [Build from source](#build-and-runtime-requirements).

### Debian 12 (amd64)

```bash
(
  set -eu
  tmp_dir=$(mktemp -d)
  trap 'rm -rf "$tmp_dir"' EXIT
  cd "$tmp_dir"

  base_url="https://github.com/mpa12/pdf-tables-to-json/releases/latest/download"
  package="pdf-tables-to-json_debian-12_amd64.deb"

  curl --fail --location --show-error "$base_url/$package" --output "$package"
  curl --fail --location --show-error "$base_url/SHA256SUMS-debian-12" --output SHA256SUMS-debian-12
  sha256sum -c SHA256SUMS-debian-12
  sudo apt install "./$package"
)
```

### Ubuntu 24.04 (amd64)

```bash
(
  set -eu
  tmp_dir=$(mktemp -d)
  trap 'rm -rf "$tmp_dir"' EXIT
  cd "$tmp_dir"

  base_url="https://github.com/mpa12/pdf-tables-to-json/releases/latest/download"
  package="pdf-tables-to-json_ubuntu-24.04_amd64.deb"

  curl --fail --location --show-error "$base_url/$package" --output "$package"
  curl --fail --location --show-error "$base_url/SHA256SUMS" --output SHA256SUMS
  sha256sum -c SHA256SUMS
  sudo apt install "./$package"
)
```

### Installation and updates

On both distributions, `apt` installs the tools in `/usr/bin` and pulls in their dependencies, including Russian and English OCR models. Run `pdf_extract_tables --version` to check the installation, then [extract your first table](quickstart.md).

**To update**, rerun the command for your distribution. It adds no APT repository, so `apt upgrade` won’t update these tools.

**To install a specific version**, replace `releases/latest/download` in `base_url` with `releases/download/<tag>`. Choose a release tag that includes both the package and the checksum file for your distribution.

### If installation fails

- **Checksum mismatch:** A new release may have appeared between downloads. Rerun the script with a specific tag. The checksum verifies file integrity, not the publisher’s identity.
- **Missing release files:** If the package is only available as a GitHub Actions artifact, the release URL won’t work. [Download, verify, and install the artifact for your distribution](../development/packaging.md#github-builds-and-distribution).

## Docker

From the repository root, run the included [two-page example](../examples/README.md). To use your own file, put it in the checkout and replace `docs/examples/sistema.pdf` with its path.

```sh
LOCAL_UID=$(id -u) LOCAL_GID=$(id -g) docker compose up -d --build
docker compose exec -T pdf-tools pdf_extract_tables docs/examples/sistema.pdf
```

After checking the result, stop the service with:

```sh
docker compose down
```

To save [the result](quickstart.md#read-the-result), append `> tables.json` to the extraction command. Use a new filename: the host shell clears an existing file before the command starts. Check the exit code before reading it.

Compose mounts the project at `/project` and names the image, container and service `pdf-tools`. The default UID and GID are `1000:1000`. The container waits for commands and exposes no port.

The Docker build compiles, runs CTest, and installs all nine executables. It requires package/model download access. The final image contains runtime dependencies and models, not the compiler or tests. Rebuild after source changes; the source mount does not rebuild installed executables.

## Build and runtime requirements

For local development, start with the [Docker build and checks](../development/contributing.md). The native commands below describe the underlying toolchain. You need C++17 and CMake 3.16 or later. CMake uses pkg-config to find OpenCV, Poppler C++, Cairo, Tesseract and Leptonica. It also looks for nlohmann JSON and threads.

The tools target Linux. They use POSIX APIs to start child processes and `/proc/self/exe` to locate the running executable in protocol mode.

On Debian, the project uses these packages:

```text
g++ cmake make pkg-config libgtest-dev libgmock-dev libopencv-dev libpoppler-cpp-dev libcairo2-dev
nlohmann-json3-dev libtesseract-dev libleptonica-dev tesseract-ocr-rus
tesseract-ocr-eng fonts-dejavu-core qpdf
```

From the project root:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 2
```

For the full test suite, follow the [native CTest instructions](../development/packaging.md#build-locally). Exact OCR checks require the pinned models, not the distribution defaults.

Tests use GoogleTest and GoogleMock, with individual cases discovered by CTest. These dependencies are only required with `BUILD_TESTING=ON` (the default) and are not installed into the runtime image. See [test commands and conventions](../../tests/README.md).

Executables are written to `build/bin/`. Optional installation:

```sh
cmake --install build --prefix "$HOME/.local"
```

The installer provides executables, not a C++ SDK. It does not install headers or export CMake targets.

- **OCR:** Install models for the languages you request. Docker and package tests share the [pinned Russian and English `tessdata_best` models](../../scripts/fetch-ocr-models.sh). Other versions may produce different text.
- **Text layers:** Put `qpdf` on `PATH` for `pdf_add_text_layer`. Fast extraction and debug do not run `qpdf`.
