#!/bin/sh
set -eu

models=${1:?Missing model directory}
revision=e12c65a915945e4c28e237a9b52bc4a8f39a0cec
mkdir -p "$models"

fetch() {
    file="$models/$1.traineddata"
    curl --fail --location --retry 3 \
        "https://raw.githubusercontent.com/tesseract-ocr/tessdata_best/$revision/$1.traineddata" \
        --output "$file"
    printf '%s  %s\n' "$2" "$file" | sha256sum --check
}

fetch rus b617eb6830ffabaaa795dd87ea7fd251adfe9cf0efe05eb9a2e8128b7728d6b6
fetch eng 8280aed0782fe27257a68ea10fe7ef324ca0f8d85bd2fd145d1c2b560bcb66ba
