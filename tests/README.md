# Тесты

- `unit/` — алгоритмы на изображениях, таблицах и JSON в памяти. Без файлового IO, OCR и запуска процессов. Библиотеки ядра пока транзитивно линкуют PDF/OCR-зависимости даже для этих тестов.
- `integration/` — файловый IO, PDF-преобразования, объединение текстовых слоёв и OCR.
- `e2e/` — полный pipeline и публичный CLI-протокол.
- `regression/` — проверки конкретных внешних PDF; требования к fixtures описаны в локальном README.
- `support/` — общая тестовая инфраструктура, без самостоятельных тестов.

Синтетические проверки регрессий остаются рядом с соответствующим алгоритмом в `unit/`. Папка `regression/` предназначена именно для внешних документов.

Тесты используют GoogleTest и GoogleMock. Регистрация отдельных кейсов через `gtest_discover_tests` находится в `tests/CMakeLists.txt`: имена CTest имеют вид `<tool>.<suite>.<case>`, а исполняемые файлы по-прежнему называются `test_<tool>`. Основные labels совпадают с папками: `unit`, `integration`, `e2e`, `regression`. Дополнительные: `fast`, `pdf`, `ocr`, `tables`, `real-pdf`. OCR-тесты имеют увеличенный таймаут.

Используйте `TEST`/`TEST_F`, стандартные `EXPECT_*` и `ASSERT_*`, а для коллекций и строк — матчеры GoogleMock (`EXPECT_THAT`, `ElementsAre`, `HasSubstr` и другие). Фатальные проверки нужны перед индексированием и разыменованием. Не создавайте собственные `main()` и функции проверки условий. Временные файлы и смену рабочего каталога оформляйте через RAII, чтобы очистка выполнялась и после неудачной проверки. Реальные PDF/OCR-сценарии не заменяются моками.

## Запуск

Локальная сборка и проверка выполняются в Docker:

```bash
docker build --target build --progress plain -t pdf-tools:gtest-build .
docker run --rm pdf-tools:gtest-build ctest --test-dir /build -L unit --output-on-failure
docker run --rm pdf-tools:gtest-build ctest --test-dir /build -R '^table_extraction\.' --output-on-failure
docker run --rm pdf-tools:gtest-build /build/bin/test_contrast --gtest_list_tests
```

Сборочный образ включает `libgtest-dev` и `libgmock-dev`; runtime-образ — нет. При `-DBUILD_TESTING=OFF` CMake не ищет GoogleTest/GoogleMock.

При добавлении кейсов отделяйте проверку алгоритма от проверки PDF-обёртки. Общие fixtures выносите в `support/` по мере появления повторяющегося кода, но ожидаемые результаты оставляйте рядом с тестом.

## GitHub Actions

Workflow `.github/workflows/ci.yml` запускается при каждом push, в pull request и вручную через Actions. Задача `native` собирает build-stage существующего Dockerfile: компилирует все CLI и тесты в Release, запускает CTest с `--output-on-failure` и проверяет установку бинарников. Зависимости и OCR-модели совпадают с Docker-сборкой проекта.

Регрессии на внешних PDF отмечаются как `Skipped`: необходимые fixtures пока не включены в репозиторий. Остальные CTest-тесты запускаются без фильтрации.

Независимая задача `php` запускает контрактные тесты bindings на PHP 8.3, затем устанавливает Laravel 12 в окружение CI и запускает Laravel smoke test. Изменения Composer-зависимостей из CI не сохраняются в репозиторий.
