# Тесты

[English](README.md) · **Русский**

- `unit/` проверяет алгоритмы на изображениях, таблицах и JSON в памяти. Эти тесты не читают файлы, не запускают OCR и не создают дочерние процессы. Через основные библиотеки проекта они по-прежнему связаны с библиотеками PDF и OCR.
- `integration/` проверяет файловые операции, преобразование PDF, объединение текстовых слоёв и OCR.
- `e2e/` проверяет весь путь от PDF до JSON и протокол CLI.
- В `support/` находится общий код для тестов, а не сами тесты.

## Написание тестов

В проекте используются GoogleTest и GoogleMock. В `tests/CMakeLists.txt` функция `gtest_discover_tests` регистрирует каждый тест отдельно.

- Имя в CTest: `<tool>.<suite>.<case>`
- Исполняемый файл: `test_<tool>`
- Основные метки: `unit`, `integration`, `e2e`
- Дополнительные метки: `fast`, `pdf`, `ocr`, `tables`

Для тестов OCR отведено больше времени.

Используйте `TEST` или `TEST_F` со стандартными проверками `EXPECT_*` и `ASSERT_*`. Для строк и коллекций подойдут `EXPECT_THAT` и сопоставители GoogleMock, например `ElementsAre` и `HasSubstr`. Перед обращением к элементу или разыменованием указателя проверяйте границы и указатели с помощью `ASSERT_*`.

Не пишите собственную функцию `main()` или вспомогательные функции для проверок. Используйте RAII, чтобы удалить временные файлы и восстановить рабочий каталог даже при сбое теста. Не подменяйте обработку PDF и OCR имитациями.

Проверяйте алгоритмы отдельно от обработки PDF. Повторяющийся код подготовки выносите в `support/`, а ожидаемые результаты оставляйте в самих тестах.

## Запуск тестов

Соберите проект и запустите тесты в Docker:

```bash
docker build --target build --progress plain -t pdf-tools:gtest-build .
docker run --rm pdf-tools:gtest-build ctest --test-dir /build -L unit --output-on-failure
docker run --rm pdf-tools:gtest-build ctest --test-dir /build -R '^table_extraction\.' --output-on-failure
docker run --rm pdf-tools:gtest-build /build/bin/test_contrast --gtest_list_tests
```

Только образ для сборки содержит `libgtest-dev` и `libgmock-dev`. С параметром `-DBUILD_TESTING=OFF` CMake не ищет GoogleTest и GoogleMock.

## GitHub Actions

GitHub Actions запускает `.github/workflows/ci.yml` при отправке изменений и при работе с запросами на слияние. Процесс можно запустить и вручную.

Задание `native` использует этап `build` из Dockerfile проекта. Оно собирает все утилиты и тесты в режиме Release, запускает CTest с параметром `--output-on-failure` и проверяет установку утилит. Зависимости и модели OCR такие же, как при локальной сборке в Docker.

CI запускает весь набор тестов без фильтров. Тесты сами создают PDF.
