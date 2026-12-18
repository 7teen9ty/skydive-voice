# Skydive Voice

**[English](#english) · [Русский](#русский)**

| Mode / Режим | Start / Запуск | Features / Возможности |
| --- | --- | --- |
| **[Output 1.2](Output/README.md)** · macOS 14.4+ | `Output/Build.command` → `Skydive Voice Output.app` | Finder, Skydive window detection, whole window or display, Apple Voice or local Qwen. [Инструкция на русском](Output/README.md#русский). |
| **Multi** · macOS 14+ | `Launch.command` | Terminal, selected region, system voices, languages and ru/en routing. Выделенная область, системные голоса и переключение ru/en. |

Both modes build locally from source. The original Multi commands are unchanged. Output can use Apple Voice without Python. To build it once from Terminal, run `bash voice build-output`. For the Output CLI, use `bash voice output`.

Оба режима собираются из исходников. Прежние команды Multi сохранены. В Output для Apple Voice не нужен Python. Соберите приложение один раз командой `bash voice build-output` или откройте `Output/Build.command` в Finder. Для запуска Output в Terminal используйте `bash voice output`.

## English

### Multi

Skydive Voice Multi reads changing text aloud from a region you select in a single macOS window. For example, it can follow a reply as it appears word by word. It reads the original text without translating it. This unofficial development version is based on Skydive Voice Fast.

> Multi's build, language list and C++ tests were checked on macOS 26.5. The interactive region and speech flow still needs a separate live check.

### First run

You need macOS 14 or later, Apple Command Line Tools or Xcode already configured with `clang++` and the macOS 14 or newer SDK, an available system voice, and a writable folder. The package contains source code. On each run, the launcher compiles it in a temporary folder beside the script. It installs nothing.

1. Extract the sources into a **new folder**. Keep Multi separate from Fast. Double-click `Launch.command` in Finder to open Terminal. The interactive prompts are in Russian.
2. Press **Enter** for Russian and English if the prompt offers `ru/en`. To use a single language, type the number of the row with the voice you want.
3. Reading requires Screen Recording permission under **System Settings → Privacy & Security**. The setting may also mention system audio. If macOS asks for access, check which process it names (Terminal or `reader`). After changing the permission, quit Terminal completely and start again.
4. Identify the window by its app, dimensions, and position. Enter its number. Move the pointer to the **top left** of the text, then the **bottom right** when prompted. Each corner is recorded after five seconds. No clicks are needed. Check the region and type `y` to start.
5. Press **Ctrl+C** in Terminal to stop. Restart to change the region or language. This clears your choices and the session history, so you might hear the current text again. To switch back to Fast, stop Multi and launch your previous copy. You can remove the Multi folder separately.

The code is unsigned and has not been notarized. Gatekeeper or your organization's policies may block it. If that happens, stop and check the source of the files and the policies on your Mac. Keep security protections enabled.

To run a trusted copy manually, open Terminal, type `cd` followed by a space, drag the extracted folder into Terminal, and press Enter. Then choose a command.

| Command | Purpose |
| --- | --- |
| `bash voice list` | List language and voice pairs without capturing the screen or speaking. |
| `bash voice demo` | Hear the selected voices read numbers without screen capture. |
| `bash voice` | Start reading. |
| `bash voice timing` | Read and report timings for each stage. |
| `bash voice test` | Run the C++17 tests without screen access. These also work on Linux. |

### Choosing a language and voice

At startup, the reader asks a single [Vision request](https://developer.apple.com/documentation/vision/vnrecognizetextrequest/supportedrecognitionlanguages%28%29) in accurate mode which languages its revision supports. The same request processes every frame. The reader matches those languages to [AppKit voices](https://developer.apple.com/documentation/appkit/nsspeechsynthesizer/availablevoices) by [locale](https://developer.apple.com/documentation/appkit/nsspeechsynthesizer/voiceattributekey/localeidentifier). The list varies by Mac. The reader checks the voice ID again when opening the synthesizer. Use `demo` to check whether you can hear it.

- **Matching rules.** Tags must match in full, ignoring case and the difference between hyphens and underscores. An `en-GB` voice cannot replace `en-US`. For `zh-Hans`, the reader also accepts `zh-CN` and `zh-Hans-CN`. For `zh-Hant`, it also accepts `zh-TW` and `zh-Hant-TW`. These strict rules may hide usable voices.
- **Two voices.** Enter selects the first voice by ID for each of `ru-RU` and `en-US`. The prompt shows both row numbers. Vision makes one recognition pass per frame with [Russian first](https://developer.apple.com/documentation/vision/vnrecognizetextrequest/recognitionlanguages). For each new stable passage, Russian letters select the Russian voice and A–Z or a–z select English. Even “Да” and “OK” are read as soon as they stabilize. The reader skips a whole passage if it mixes alphabets, contains only numbers or punctuation, or includes unsupported characters such as emoji. Skipped passages still count toward repeat detection. Other languages that use the same letters can trigger the wrong voice.
- **One voice.** Enter a row number to use one recognition language and one voice for all nonempty passages, including numbers and foreign words. This works well for mixed text if a single pronunciation is acceptable. The selected recognition language does not guarantee the language of the result.
- **Missing voices.** If either pair is missing, choose an available row. With no pairs, an invalid selection, an unavailable voice, or a Vision error, reading cannot start or stops. The reader never substitutes the default system voice.

### Troubleshooting

Start with `list` and `demo`. If compilation fails, check your SDK version and the active developer tools path with `xcode-select -p`. If the window list is empty, check Screen Recording permission. Keep the window size, zoom level, and text layout fixed. If the window disappears or changes size, start again. The region moves with the window. It stays in place when the content scrolls.

Select a small area of high-contrast text without interface controls. Rapid changes may never stabilize. The reader keeps no queue while speaking and may miss intermediate text. Early reading and repeat detection are less reliable for languages that do not use spaces or the sentence endings `.`, `!`, and `?`. The reader replaces `[` with a space before synthesis to prevent embedded speech commands.

### Privacy

ScreenCaptureKit captures the selected window. Only the selected crop goes to Vision. Before each capture, the reader checks the window ID, its owner's process ID, and the window size. The program makes no network service calls, saves no frames or recognized text to disk, and does not print recognized text in Terminal. It holds the current result and up to eight history entries in session memory.

Terminal displays app names, coordinates, locales, voice IDs, and optional timings. Consider who can see the Terminal history or hear the speech. macOS system services have not been audited separately.

### Tests and latency

`Gate.hpp` is unchanged from Fast. The synthetic test replays the same stream with and without voice selection. Reading starts after two matching observations or when two successive versions of growing text share a complete opening sentence. Choosing the voice requires no extra polling cycle.

The table shows **simulated milliseconds** from the first frame until a passage is ready. These values do not measure audio latency on a Mac.

| Simulated work per frame (ms) | “Да”, Fast / Multi | Growing reply, Fast / Multi |
| --- | --- | --- |
| 0 | 250 / 250 | 500 / 500 |
| 150 | 400 / 400 | 650 / 650 |
| 400 | 840 / 840 | 1280 / 1280 |

The C++ tests cover language and voice selection, empty input, simulated error states, repeats, a busy voice, and window filtering. Use a controlled window to verify Multi capture and speech on your Mac. AppKit's `NSSpeechSynthesizer` is deprecated and may offer a limited set of voices.

To compare versions on the same Mac, run `bash voice timing` in Fast and Multi one at a time using the same text and region. Compare the polling interval, window lookup, capture, OCR, time waiting for stable text and an idle voice, the synthesis call, and `tts_first_word_ms`. That last value tracks the first-word callback. It cannot tell you when the sound actually became audible.

### Source and license

`Reader.mm` connects window capture, text recognition, and system speech. `Languages.hpp` selects the language and voice. `Gate.hpp` waits for stable text and suppresses repeats. `Launch.command` and `voice` start the local build. `tests.cpp` contains the synthetic checks.

The project's code and documentation use the [MIT License](LICENSE). System components are distributed separately under their own terms. See [third-party components](THIRD_PARTY.md) (in Russian). Skydive Voice Multi is an independent project with no official affiliation with Apple or OpenAI.

[Back to top](#skydive-voice) · [Читать на русском](#русский)

## Русский

[Read in English](#english)

### Multi

Skydive Voice Multi — неофициальная утилита для macOS. Она читает вслух меняющийся текст в выбранной области одного окна. Например, так можно слушать ответ, который появляется по словам. Утилита читает текст на языке оригинала без перевода. Это версия в разработке на основе Skydive Voice Fast.

> На macOS 26.5 проверены сборка Multi, список языковых пар и тесты C++. Живую проверку чтения выделенной области следует провести отдельно.

### Первый запуск

Понадобятся macOS 14 или новее, уже настроенные Apple Command Line Tools либо Xcode с clang++ и SDK macOS 14+, доступный системный голос и папка с правом записи. Архив содержит исходники. При каждом запуске скрипт компилирует их во временной папке рядом с собой. Ничего не устанавливает.

1. Распакуйте архив с исходниками в **новую** папку. Не объединяйте её с Fast. Откройте `Launch.command` двойным щелчком в Finder. Появится окно Terminal с подсказками на русском языке.
2. Нажмите Enter для русского и английского, если этот вариант предложен. Для одного языка введите номер строки с нужным голосом.
3. Для чтения нужна «Запись экрана» в настройках macOS → Конфиденциальность и безопасность. Название раздела может включать системный звук. Если система запросит доступ, проверьте указанный процесс (Terminal или reader). После изменения разрешения полностью закройте Terminal и повторите запуск.
4. Выберите номер окна по приложению, размеру и положению. По подсказкам наведите указатель сначала на верхний левый, затем на нижний правый угол текста. На каждую точку даётся пять секунд, щёлкать не нужно. Проверьте область и введите y для начала.
5. Для остановки нажмите Ctrl+C в Terminal. Для смены языка или области запустите заново. Выбор и история сбрасываются, текущий текст может прозвучать снова. Для возврата к Fast остановите Multi и запустите старую копию. Папку Multi можно убрать отдельно.

Код не подписан и не нотарифицирован. Gatekeeper или правила организации могут запретить запуск. При блокировке остановитесь и проверьте происхождение файлов и правила Mac. Не отключайте защиту. Для ручного запуска доверенной копии откройте Terminal, напечатайте cd и пробел, перетащите распакованную папку в окно, нажмите Enter и выполните нужную команду.

| Команда | Что произойдёт |
| --- | --- |
| `bash voice list` | Список пар без захвата и речи |
| `bash voice demo` | Проверка выбранных голосов на числах без захвата |
| `bash voice` | Обычное чтение |
| `bash voice timing` | Чтение с выводом времени этапов |
| `bash voice test` | Тесты C++17 без доступа к экрану, работают и в Linux |

### Выбор языка и голоса

При запуске один запрос [Vision](https://developer.apple.com/documentation/vision/vnrecognizetextrequest/supportedrecognitionlanguages%28%29) в режиме accurate сообщает поддерживаемые языки для своей ревизии. Этот же объект обрабатывает кадры. Программа сопоставляет их с [голосами AppKit](https://developer.apple.com/documentation/appkit/nsspeechsynthesizer/availablevoices) по [локали](https://developer.apple.com/documentation/appkit/nsspeechsynthesizer/voiceattributekey/localeidentifier). Список зависит от Mac. Идентификатор голоса проверяется повторно при создании синтезатора. Реальную слышимость проверьте через demo.

- Регистр и различие между дефисом и подчёркиванием не важны. Остальная часть тега должна совпасть целиком. en-GB не заменяет en-US. Для OCR zh-Hans допускаются также zh-CN и zh-Hans-CN, для zh-Hant допускаются zh-TW и zh-Hant-TW. Консервативное правило может скрыть пригодные варианты.
- Enter выбирает первые по идентификатору голоса ru-RU и en-US. Их номера показаны в приглашении. [Приоритет OCR](https://developer.apple.com/documentation/vision/vnrecognizetextrequest/recognitionlanguages) у русского. Один проход на кадр. Для каждого нового стабильного фрагмента русские буквы дают русский голос, A–Z и a–z дают английский. «Да» и «OK» читаются сразу после стабилизации. Смесь алфавитов, одни цифры или знаки и символы вне разрешённого набора (например, эмодзи) пропускаются целиком и учитываются в истории повторов. Это эвристика по буквам. Слова других языков с тем же алфавитом могут прозвучать ошибочно.
- Номер строки фиксирует один язык OCR и один голос для всех непустых фрагментов, включая числа и иностранные вставки. Используйте для смешанного текста, если подходит одно произношение. Выбор языка OCR не гарантирует язык результата.
- Если одной пары нет, введите номер имеющейся. Без пар, при неверном выборе, недоступности выбранного голоса или ошибке Vision чтение не начинается либо останавливается. Подстановки системного голоса нет.

### Если чтение не работает

Сначала проверьте list и demo. При ошибке сборки проверьте версию SDK и выбранный путь инструментов командой xcode-select -p. Если список окон пуст, проверьте разрешение записи экрана. Не меняйте размер окна, масштаб и расположение текста во время сеанса. При исчезновении окна или изменении размера нужен новый запуск. Область следует за окном, но не за содержимым.

Выделите небольшой участок контрастного текста без элементов интерфейса. Быстро меняющиеся строки могут не успеть стабилизироваться. Во время речи очередь не накапливается, промежуточный текст может потеряться. Для языков без пробелов и точек . ! ? раннее чтение и отсечение повторов менее точны. Символ [ заменяется пробелом перед синтезом для защиты от встроенных команд речи.

### Приватность

ScreenCaptureKit получает изображение выбранного окна, Vision получает только вырезанную область. Перед каждым снимком сверяются ID окна, PID владельца и размер. Программа не вызывает сетевые сервисы, не записывает кадры или распознанный текст в файлы и не печатает текст в терминал. Текущий результат и до восьми состояний истории остаются в памяти сеанса. В терминале видны приложения, координаты, локали, ID голосов и при желании времена. Учитывайте историю Terminal и слышимость речи. Системные службы macOS отдельно не аудировались.

### Проверка и задержка

Gate.hpp совпадает с Fast. Тест воспроизводит один и тот же поток с маршрутизацией и без неё. Для чтения нужны два совпадения либо законченное предложение в общем начале растущего текста. Дополнительного цикла для выбора голоса нет.

| Заданная работа на кадр, мс | «Да», Fast / Multi | Растущий ответ, Fast / Multi |
| --- | --- | --- |
| 0 | 250 / 250 | 500 / 500 |
| 150 | 400 / 400 | 650 / 650 |
| 400 | 840 / 840 | 1280 / 1280 |

В таблице показано **модельное время** в миллисекундах от первого кадра до выдачи фрагмента. Фактическую задержку звука на Mac не измеряли. Тесты C++ проверяют правила выбора, пустой ввод, ошибки по моделируемым статусам, повторы, занятый голос и фильтр окна. Для проверки захвата и озвучивания Multi используйте окно с контрольной фразой. Класс `NSSpeechSynthesizer` из AppKit устарел и может предлагать ограниченный набор голосов.

Для сравнения на одном Mac выполните `bash voice timing` в обеих копиях по очереди на одинаковом тексте и области. Сравните период, поиск окна, захват, OCR, ожидание стабильности и освобождения голоса, вызов синтеза и `tts_first_word_ms`. Последнее поле зависит от обратного вызова первого слова и не измеряет физическое начало звука.

### Исходники и лицензия

`Reader.mm` связывает захват окна, распознавание и системную речь. `Languages.hpp` выбирает язык и голос, `Gate.hpp` удерживает стабильные фрагменты и подавляет повторы. `Launch.command` и `voice` запускают локальную сборку, `tests.cpp` содержит синтетические проверки.

Код и документация проекта распространяются по [лицензии MIT](LICENSE). Системные компоненты поставляются отдельно на собственных условиях. Подробнее о них — в [описании сторонних компонентов](THIRD_PARTY.md). Skydive Voice Multi — независимый проект без официальной связи с Apple или OpenAI.

[Наверх](#skydive-voice) · [Read in English](#english)
