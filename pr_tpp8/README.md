# pr_tpp8 — Варіант 9 (Система моніторингу серверів)

Сутності: Server (основна) та Metric (залежна), зв'язок 1:N через Metric.serverId -> Server.id.

## Збирання (Windows, Visual Studio 2022+ / CMake)

1. Встановити Visual Studio з робочим навантаженням «Розробка класичних застосунків на C++».
2. Встановити vcpkg, наприклад у C:\vcpkg:
       git clone https://github.com/microsoft/vcpkg C:\vcpkg
       C:\vcpkg\bootstrap-vcpkg.bat
3. Задати змінну середовища VCPKG_ROOT = C:\vcpkg і перезапустити Visual Studio.
4. У каталозі проєкту виконати:
       C:\vcpkg\vcpkg.exe x-update-baseline --add-initial-baseline
5. Відкрити папку проєкту у Visual Studio (File -> Open -> Folder) або виконати з «x64 Native Tools Command Prompt»:
       cmake --preset default
       cmake --build build
       build\pr_tpp8.exe

## Очікуваний результат

- Після підготовки даних: 5 серверів / 15 метрик.
- Після COMMIT: 6 / 16. Після ROLLBACK кількості не змінюються.
- У server_no_transaction.db без транзакції залишається 1 сервер і 0 метрик.

---

## Лабораторна робота №10 — поведінкові патерни (варіант 9)

Залежна сутність: **Metric** (стани State). Патерни:

| Патерн | Де реалізовано | Опис |
|---|---|---|
| State | `MetricState.h`, `MetricProcessor.h` | Отримана → Перевірена → Опрацьована; окремий стан Некоректна. Недопустимі операції кидають `std::logic_error` без зміни стану. |
| Strategy | `DeviationStrategy.h` | Абсолютне, відносне і нормоване відхилення від нормативу; `setStrategy()` змінює алгоритм під час виконання. |
| Observer | `MonitoringEvents.h` | Події `Received`, `ThresholdExceeded`; підписники `MonitoringJournal` і `AlertSystem`; підписки через `weak_ptr`. |
| Chain of Responsibility (додатковий) | `MetricValidation.h` | Ланцюжок перевірки показань: обов'язкові поля → допустиме відхилення > 0. |

Збереження: кожен перехід стану виконується в одній транзакції SQLite (`MetricRepository::applyTransition`): оновлення `Metric` і запис у таблицю `MetricStateHistory`. Якщо будь-яка частина падає, обидві зміни відкочуються.

Нові поля `Metric`: `normValue`, `allowedDeviation`, `deviation`, `state`. Нова таблиця: `MetricStateHistory`.

### Тести

Окремий target `pr_tpp8_tests` (`tests/MonitoringTests.cpp`). Запуск:

```
cmake --build build --target pr_tpp8_tests
build\Debug\pr_tpp8_tests.exe   (шлях залежить від конфігурації)
```

Очікуваний результат: `All tests passed (42 checks)`. Також можна запускати через `ctest --test-dir build`.

### Очікуваний результат демонстрації моніторингу (останній блок pr_tpp8.exe)

- `cpu_usage`: відхилення 12 > 10 → `Processed`, один алерт.
- `ram_usage`: відносне відхилення 7.5 % > 5 % → `Processed`, другий алерт.
- `disk_usage`: нормоване відхилення 0.8 ≤ 1 → `Processed`, алерту немає.
- `cache_hits`: допустиме відхилення 0 → `Invalid`.
- `net_latency`: спроба `process()` з `Received` відхилена, стан не змінився.
