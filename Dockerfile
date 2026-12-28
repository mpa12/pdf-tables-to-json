FROM debian:bookworm-slim AS ocr-models
RUN apt-get update && apt-get install -y --no-install-recommends ca-certificates curl \
    && rm -rf /var/lib/apt/lists/*
RUN mkdir /models && for language in rus eng; do \
    curl --fail --location --retry 3 \
        "https://raw.githubusercontent.com/tesseract-ocr/tessdata_best/e12c65a915945e4c28e237a9b52bc4a8f39a0cec/${language}.traineddata" \
        -o "/models/${language}.traineddata" || exit 1; \
    done

FROM debian:bookworm-slim AS development

RUN apt-get update && apt-get install -y --no-install-recommends \
    g++ cmake make pkg-config libgtest-dev libgmock-dev libopencv-dev libpoppler-cpp-dev libcairo2-dev nlohmann-json3-dev \
    libtesseract-dev libleptonica-dev tesseract-ocr-rus tesseract-ocr-eng fonts-dejavu-core qpdf \
    && rm -rf /var/lib/apt/lists/*

COPY --from=ocr-models /models/ /usr/share/tesseract-ocr/5/tessdata/
WORKDIR /src

# Local checks only. Mount the sources read-only at /src and build out of tree.
FROM development AS analysis
RUN apt-get update && apt-get install -y --no-install-recommends clang-tidy-14 clang-format-14 \
    && rm -rf /var/lib/apt/lists/*

FROM development AS sources
COPY CMakeLists.txt README.md ./
COPY cmake cmake/
COPY apps apps/
COPY src src/
COPY tests tests/

FROM sources AS coverage
RUN cmake -S . -B /build -DCMAKE_BUILD_TYPE=Debug \
        -DCMAKE_CXX_FLAGS_DEBUG="-O0 --coverage -fprofile-update=atomic" \
    && cmake --build /build --parallel 2 \
    && ctest --test-dir /build --output-on-failure
COPY .github/coverage.py ./
CMD ["python3", "coverage.py"]

FROM sources AS build
RUN cmake -S . -B /build -DCMAKE_BUILD_TYPE=Release \
    && cmake --build /build --parallel 2 \
    && ctest --test-dir /build --output-on-failure \
    && cmake --install /build

FROM debian:bookworm-slim
RUN apt-get update && apt-get install -y --no-install-recommends \
    libopencv-imgproc406 libpoppler-cpp0v5 libcairo2 fonts-dejavu-core \
    libtesseract5 liblept5 tesseract-ocr-rus tesseract-ocr-eng qpdf \
    && rm -rf /var/lib/apt/lists/*
COPY --from=ocr-models /models/ /usr/share/tesseract-ocr/5/tessdata/
COPY --from=build /usr/local/bin/ /usr/local/bin/
WORKDIR /project
CMD ["sleep", "infinity"]
