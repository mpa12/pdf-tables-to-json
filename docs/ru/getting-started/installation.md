# Установка

[English](../../getting-started/installation.md) · **Русский**

[Debian 12](#debian-12-amd64) · [Ubuntu 24.04](#ubuntu-2404-amd64) · [Docker](#docker) · [Сборка из исходного кода](#требования-для-сборки-и-запуска)

## Установка утилит командной строки

Чтобы установить последнюю версию с GitHub, выполните команду для своего дистрибутива. Перед установкой каждая команда проверяет контрольную сумму пакета по алгоритму SHA-256. Для других систем см. раздел [«Сборка из исходного кода»](#требования-для-сборки-и-запуска).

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

### Установка и обновление

В обоих дистрибутивах `apt` устанавливает утилиты в `/usr/bin` и загружает их зависимости, в том числе модели OCR для русского и английского языков. Проверьте установку командой `pdf_extract_tables --version`, затем [извлеките первую таблицу](quickstart.md).

**Чтобы обновить утилиты**, повторите команду для своего дистрибутива. Она не добавляет репозиторий APT, поэтому `apt upgrade` не обновит эти утилиты.

**Чтобы установить определённую версию**, замените `releases/latest/download` в значении `base_url` на `releases/download/<tag>`. Выберите тег выпуска, в котором есть и пакет, и файл контрольных сумм для вашего дистрибутива.

### Если установка не удалась

- **Контрольная сумма не совпадает.** Возможно, между двумя загрузками вышла новая версия. Запустите скрипт повторно, указав конкретный тег. Контрольная сумма подтверждает целостность файла, но не личность издателя.
- **В выпуске нет нужных файлов.** Если пакет доступен только как артефакт GitHub Actions, ссылка на выпуск не сработает. [Скачайте, проверьте и установите артефакт для своего дистрибутива](../development/packaging.md#сборка-на-github-и-распространение-пакетов).

## Docker

Из корневого каталога репозитория запустите [пример с двухстраничным PDF](../examples/README.md) из комплекта поставки. Чтобы обработать свой файл, поместите его в локальную копию репозитория и укажите путь к нему вместо `docs/examples/sistema.pdf`.

```sh
LOCAL_UID=$(id -u) LOCAL_GID=$(id -g) docker compose up -d --build
docker compose exec -T pdf-tools pdf_extract_tables docs/examples/sistema.pdf
```

Проверьте результат и остановите сервис командой:

```sh
docker compose down
```

Чтобы сохранить [результат](quickstart.md#изучите-результат), добавьте `> tables.json` в конец команды извлечения. Выберите новое имя файла: командная оболочка хост-системы очистит существующий файл ещё до запуска команды. Прежде чем читать файл, проверьте код завершения.

Compose монтирует проект в `/project` и присваивает образу, контейнеру и сервису имя `pdf-tools`. По умолчанию UID и GID равны `1000:1000`. Контейнер ожидает команд и не открывает сетевых портов.

При сборке Docker-образа проект компилируется, затем запускается CTest и устанавливаются все девять исполняемых файлов. Для сборки нужен доступ к источникам пакетов и моделей. В итоговый образ входят модели и зависимости для запуска, но не компилятор и не тесты. После изменения исходного кода пересоберите образ: монтирование каталога с исходниками не приводит к пересборке установленных программ.

## Требования для сборки и запуска

Для локальной разработки начните со [сборки и проверок в Docker](../development/contributing.md). Ниже приведены команды для работы с теми же инструментами без Docker. Понадобятся C++17 и CMake версии 3.16 или новее. Для поиска OpenCV, Poppler C++, Cairo, Tesseract и Leptonica CMake использует pkg-config. Кроме того, CMake ищет nlohmann JSON и библиотеку поддержки потоков.

Утилиты предназначены для Linux. Для запуска дочерних процессов они используют API POSIX, а в режиме протокола определяют путь к запущенной программе через `/proc/self/exe`.

В Debian проект использует следующие пакеты:

```text
g++ cmake make pkg-config libgtest-dev libgmock-dev libopencv-dev libpoppler-cpp-dev libcairo2-dev
nlohmann-json3-dev libtesseract-dev libleptonica-dev tesseract-ocr-rus
tesseract-ocr-eng fonts-dejavu-core qpdf
```

Выполните из корневого каталога проекта:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 2
```

Чтобы запустить все тесты, следуйте [инструкции по запуску CTest без Docker](../development/packaging.md#локальная-сборка). Для проверок на точное совпадение результатов OCR нужны зафиксированные в проекте версии моделей, а не стандартные модели из дистрибутива.

Тесты используют GoogleTest и GoogleMock. CTest автоматически находит отдельные тестовые случаи. Эти зависимости нужны только при `BUILD_TESTING=ON` (значение по умолчанию) и не входят в образ для запуска утилит. См. [команды и правила тестирования](../../../tests/README.ru.md).

Исполняемые файлы появятся в `build/bin/`. При желании их можно установить:

```sh
cmake --install build --prefix "$HOME/.local"
```

Установщик предоставляет исполняемые файлы, а не SDK для C++. Он не устанавливает заголовочные файлы и не экспортирует цели CMake.

- **OCR:** установите модели для языков, которые собираетесь использовать. В Docker и при тестировании пакетов используются одни и те же [фиксированные версии моделей `tessdata_best` для русского и английского языков](../../../scripts/fetch-ocr-models.sh). С другими версиями текст может отличаться.
- **Текстовые слои:** убедитесь, что `qpdf` доступна через `PATH` для запуска из `pdf_add_text_layer`. При быстром извлечении и отладке `qpdf` не запускается.
