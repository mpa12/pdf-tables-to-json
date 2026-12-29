# pdf-tables-to-json

[English](README.md) · **Русский**

[![Покрытие строк кода](https://raw.githubusercontent.com/mpa12/pdf-tables-to-json/coverage-badge/coverage.svg)](docs/ru/development/contributing.md#покрытие-строк-кода)

Извлекайте таблицы с видимыми границами ячеек из цифровых и отсканированных PDF в JSON. Инструменты работают локально: читают текстовый слой PDF, а когда это необходимо, распознают русский и английский текст с помощью OCR.

[Установка](docs/ru/getting-started/installation.md) · [Быстрый старт](docs/ru/getting-started/quickstart.md) · [Примеры](docs/ru/examples/README.md) · [Бенчмарки](#бенчмарки) · [Документация](docs/ru/README.md) · [PHP и Laravel](https://github.com/mpa12/pdf-tables-to-json-php)

## Извлечение таблиц

Установите CLI и из корня репозитория запустите команду для [двухстраничного финансового отчёта](docs/examples/sistema.pdf):

```sh
pdf_extract_tables docs/examples/sistema.pdf
```

**Исходный документ** · Фрагмент отчёта о движении денежных средств на второй странице:

![Строки отчёта о движении денежных средств с кодами и суммами за 2021 и 2020 годы](docs/assets/sistema-input.png)

**Результат** · Три строки четвёртой таблицы из [полного JSON](docs/examples/sistema.json):

```json
[
  ["дивидендов", "4114", "21,424,182", "34,414,593"],
  ["прочие поступления", "4119", "798,053", "304,721"],
  ["Платежи – всего", "4120", "(32,659,762)", "(35,761,860)"]
]
```

У каждой таблицы есть номер страницы `page` и массив строк `table`. Все значения, включая коды и суммы в скобках, передаются как строки. Объединённая ячейка встречается один раз, поэтому число ячеек в строках может различаться. [Подробнее о формате JSON](docs/ru/reference/json-output.md).

> [!NOTE]
> Для работы CLI нужны видимые границы ячеек. Одних пробелов для разделения столбцов недостаточно. Сверяйте важные числа с оригиналом, особенно на [отсканированных страницах](docs/ru/examples/README.md#скан-бухгалтерского-баланса).

<!-- benchmark:start -->

## Бенчмарки

Вариантов обработки на ЦП: 5 · Синтетических PDF: 35 · Таблиц: 33 · Эталонных ячеек: 405 · 2026-12-29

Локальная предварительная сборка: pdf-tables-to-json 0.7.0 · коммит `c6a1d7bf2098` (есть изменения в исходниках) · SHA-256 исходников `71d926debf46`. Для остальных библиотек перед запуском выбраны стабильные версии из PyPI.

| Библиотека | Ячейки без ошибок ↑ | Числа без ошибок ↑ | Холодный запуск, медиана ↓ | Пик памяти при запуске ↓ |
| --- | --- | --- | --- | --- |
| pdf-tables-to-json | 79.5% | 79.6% | 547 ms | 181.5 MiB |
| PyMuPDF | 37.5% | 35.4% | 2.78 s | 256.9 MiB |
| pdfplumber | 32.3% | 28.3% | 176 ms | 34.8 MiB |
| Camelot | 39.8% | 38.1% | 682 ms | 138.3 MiB |
| PaddleOCR | 14.8% | 7.1% | 8.22 s | 925.0 MiB |

Качество оценивали на 37 стр. выборки dev, время — на 10 из них (повторов: 5). Фоновую нагрузку на машину не проверяли. Не все библиотеки поддерживают OCR.

[Полный отчёт и методика измерений](docs/ru/benchmark/README.md)

<!-- benchmark:end -->

## Обработка своего PDF

```sh
pdf_extract_tables input.pdf
```

Команда выводит JSON в stdout без промежуточных файлов. Код завершения `0` и пустой массив `[]` означают, что ни одна таблица не попала в результат. При ошибке не используйте содержимое stdout. Чтобы отключить OCR, выполните `pdf_extract_tables input.pdf --text-mode native`.

<a id="native-utilities"></a>

## Установка CLI

[Debian 12](docs/ru/getting-started/installation.md#debian-12-amd64) · [Ubuntu 24.04](docs/ru/getting-started/installation.md#ubuntu-2404-amd64) · [Docker](docs/ru/getting-started/installation.md#docker) · [Сборка из исходного кода](docs/ru/getting-started/installation.md#требования-для-сборки-и-запуска)

## Документация

- [Запуск CLI](docs/ru/reference/cli.md) и интеграция через [протокол JSON](docs/ru/reference/json-protocol.md) или [C++](docs/ru/integration/cpp.md).
- [Как работает извлечение таблиц](docs/ru/guides/how-it-works.md), [диагностика результата](docs/ru/guides/visual-debugging.md) и [частые вопросы](docs/ru/faq.md).
- [Разработка и тестирование](docs/ru/development/README.md).
