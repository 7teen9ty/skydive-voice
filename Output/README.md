# Skydive Voice Output 1.2

[English](#english) · [Русский](#русский) · [Multi](../README.md)

## English

Output reads a whole window or a display with Apple Voice or optional local Qwen speech. The interface is in Russian. For drawing a region, choosing system voices by locale or using automatic ru/en routing, keep using [Multi](../README.md).

### Build and run

1. On macOS 14.4 or newer, use a writable checkout and configured Apple Command Line Tools or Xcode with a recent macOS SDK. Open **Build.command** in this folder, or run `bash voice build-output` at the repository root. The command compiles and locally signs **Output/Skydive Voice Output.app**. No model, Python or network is needed to build it. Move any earlier build out of this folder before rebuilding. The app has no Developer ID signature or notarization. Respect macOS security warnings.
2. Open **Skydive Voice Output.app** in Finder. No Terminal is needed during reading. You can preview a voice with **Прослушать** and stop it with **Остановить**. The initial selection is Apple Voice without a local model, or Qwen Sohee with a configured runtime. The app does not switch voices if synthesis fails.
3. **Тестовое окно** creates a private test window, checks two exact OCR results and speaks the test phrase. For external reading choose **Выбрать источник…**. Show a stationary test phrase in Skydive first, for example “Проверка окна”. Output does not launch Skydive or create its windows.
4. Choose **Найти вывод Skydive**. Verify the preview and leave the phrase visible during the second check. **Начать без логов** starts without logs, **Начать с логами** shows technical timings. Use **Стоп** to end the session. If there is no single match, retry with **Повторить поиск**. **Выбрать вручную…** offers an explicit choice of any visible window or an entire display.
5. For other apps or a display, macOS must already allow Screen Recording for the launching app. The label may also mention system audio. Output checks access without requesting it. If you choose to grant access, use System Settings → Privacy & Security and add the built app if needed. Reopen it afterwards. A new build or the Terminal route may need separate permission.

### Detection, data and limitations

Only after you request a search, Output enumerates visible windows and captures each display-sized window of the verified Skydive process (`com.openai.sky.dive`) individually. It compares two Vision results per candidate. At least six letters or digits must match, ignoring punctuation, spaces and case. Other candidates must have at most one letter or digit per frame. The proposed window must also have layer 102, observed in Skydive 26.1216.1002597. This is a compatibility check and may change. No stored window numbers, fixed text positions or color presets are used.

The GUI shows a short OCR preview. After confirmation Output checks the window set, the same source and the text again. Ambiguity, a different process, an unavailable frame or a changed layout can block detection. Mirroring and non-full-size overlays may require manual selection. During reading, two short retries cover a missing Skydive window. If validation still fails, the session ends. There is no automatic switch to another window or a monitor.

For a small high-contrast caption on a transparent Skydive surface the reader removes transparent margins, normalizes polarity and enlarges the area when appropriate. It processes the full selected source without requiring corner selection. Fast-changing text may be skipped while speaking. Russian OCR is required, with English added when available. Apple uses the current macOS system voice. Qwen uses one selected voice, preferring Russian for Cyrillic or numbers and English for Latin-only passages.

**Privacy.** A whole display may include unrelated windows and notifications. Hide Terminal before display reading. Even a single window may include other text. A screen reader can speak private content aloud. The reader holds frames, text and speech audio in memory. It does not log OCR text. Terminal can show app names, identifiers and geometry. The optional worker runs with local model loading, offline settings and a macOS profile denying external IP traffic. That profile is not a general filesystem sandbox. Use trusted dependencies. Only the separate `previews` command writes audio examples, from a fixed sentence.

## Русский

Output читает целиком окно или монитор с помощью Apple Voice либо локальной Qwen. Для выделения области, выбора системного голоса по языку и переключения ru/en используйте [Multi](../README.md).

### Сборка и запуск

1. Нужны macOS 14.4 или новее, папка с правом записи и настроенные Apple Command Line Tools или Xcode с современным SDK macOS. Откройте **Build.command** в этой папке или выполните `bash voice build-output` из корня репозитория. Результат — **Output/Skydive Voice Output.app**. Для сборки не нужны Python, модель или сеть. Перед повторной сборкой переместите предыдущую сборку из этой папки. Подпись локальная, без Developer ID и нотарификации. Учитывайте предупреждения macOS.
2. Запускайте **Skydive Voice Output.app** через Finder. Держать Terminal открытым не нужно. Без модели изначально выбран Apple Voice, с настроенной Qwen — Sohee. Прослушивание примера не меняет выбор. При ошибке голос не подменяется.
3. **Тестовое окно** показывает собственную контрольную фразу, проверяет два точных результата OCR и озвучивает её. Для обычного чтения нажмите **Выбрать источник…**. Покажите в самом Skydive неподвижную фразу, например «Проверка окна». Утилита не запускает Skydive и не создаёт его окна.
4. Нажмите **Найти вывод Skydive** и сверьте фрагмент. Выберите **Начать без логов** или **Начать с логами**. Оставьте надпись на месте до завершения повторной проверки. Для остановки нажмите **Стоп**. При неоднозначности используйте **Повторить поиск** или **Выбрать вручную…**. Ручной режим позволяет явно выбрать любое видимое окно или монитор.
5. Для захвата стороннего окна или экрана нужен уже выданный доступ к записи экрана. Утилита проверяет его без запроса прав. Если вы решили разрешить доступ, добавьте собранное приложение в раздел «Запись экрана и системного аудио» в настройках конфиденциальности macOS и заново откройте его. После пересборки или для Terminal может потребоваться отдельное разрешение.

### Определение источника и приватность

При поиске программа получает список видимых окон, сверяет идентификатор приложения `com.openai.sky.dive`, процесс и границы монитора. Она отдельно захватывает по два кадра каждого подходящего полноразмерного окна Skydive. Нужны совпадение как минимум шести букв или цифр без учёта регистра, пробелов и пунктуации и не более одного такого знака на кадр в остальных окнах. Слой 102 служит дополнительным условием, проверенным в Skydive 26.1216.1002597. В другой версии слой может измениться. При зеркальных мониторах и окнах иного размера может понадобиться ручной выбор.

В диалоге виден фрагмент распознанного текста. После подтверждения утилита снова проверяет состав окон, источник и текст. При неоднозначности чтение не начинается. Номера окон между запусками не сохраняются. Если при чтении окно Skydive временно исчезло, выполняются две короткие повторные проверки. При потере источника чтение останавливается без переключения на другое окно или экран.

Для небольшой контрастной надписи на прозрачном фоне Skydive обработчик убирает прозрачные поля, при необходимости инвертирует тёмную подложку и увеличивает надпись. Указывать координаты не нужно. Нужна поддержка русского в Vision, при наличии добавляется английский. Apple Voice использует системный голос macOS. Qwen читает одним голосом, предпочитая русский для кириллицы или чисел и английский для латиницы без кириллицы. Быстрые изменения во время озвучивания могут быть пропущены.

При выборе монитора могут прозвучать другие окна и уведомления. Сверните Terminal до начала чтения экрана. Кадры, распознанный текст и звук чтения остаются в памяти приложения. В логи не записывается распознанная фраза. В Terminal могут быть видны имена приложений, номера и геометрия окон. Для Qwen используется локальная загрузка, автономный режим и профиль macOS с запретом внешнего IP-трафика. Профиль не изолирует всю файловую систему. Используйте доверенные зависимости. Только отдельная команда `previews` сохраняет аудиопримеры из заданной строки.

## Optional local Qwen / Локальная Qwen по желанию

Apple Voice works without these steps. For Qwen use a trusted, separate runtime outside the repository. The paths below work in Finder. For the CLI only, `SKYDIVE_QWEN_HOME` can point to another absolute directory. Do not point it at an untrusted project, as Output will run its Python interpreter.

Для Apple Voice этот раздел можно пропустить. Для Qwen подготовьте доверенное окружение вне репозитория. Путь ниже подходит для Finder. В Terminal можно задать другой абсолютный путь через `SKYDIVE_QWEN_HOME`. Приложение запустит интерпретатор Python из указанной папки.

```text
~/Library/Application Support/Skydive Voice/Qwen/
  .venv/bin/python
  model/                     # config.json, model.safetensors, tokenizer files, …
    speech_tokenizer/        # config.json, model.safetensors, …
  Previews/                  # optional, generated separately
    01-Vivian.wav
    02-Serena.wav
    03-Ono_Anna.wav
    04-Sohee.wav
```

The optional example below **downloads packages and weights** for a new environment. Review the [official package](https://pypi.org/project/qwen-tts/0.1.1/), [Qwen instructions](https://github.com/QwenLM/Qwen3-TTS) and [model revision](https://huggingface.co/Qwen/Qwen3-TTS-12Hz-0.6B-CustomVoice/tree/85e237c12c027371202489a0ec509ded67b5e4b5) first. These are key versions from one working Apple Silicon setup, not a complete dependency lock.

Следующий пример **скачивает зависимости и веса** в новое окружение. Сначала проверьте указанные выше источники. Это основные версии из проверенного окружения Apple Silicon. Полный набор транзитивных зависимостей может меняться.

```bash
(
  set -eu
  root="$HOME/Library/Application Support/Skydive Voice/Qwen"
  test ! -e "$root" && test ! -L "$root" || exit 1
  mkdir -p "$root"
  python3.12 -m venv "$root/.venv"
  "$root/.venv/bin/python" -m pip install qwen-tts==0.1.1 torch==2.10.0 torchaudio==2.10.0 \
    transformers==4.57.3 accelerate==1.12.0 huggingface-hub==0.36.2 soundfile==0.14.0
  "$root/.venv/bin/hf" download Qwen/Qwen3-TTS-12Hz-0.6B-CustomVoice \
    --revision 85e237c12c027371202489a0ec509ded67b5e4b5 --local-dir "$root/model"
)
```

Run `bash voice previews` once at the repository root to synthesize four local examples. An existing `Previews` directory is left intact. The reader works without the examples. Qwen runs on CPU in FP32 with four threads and returns a complete audio clip for each chunk. The runtime requires `/usr/bin/sandbox-exec`. If it is unavailable, use Apple Voice. No service or automatic download starts with the reader.

Для предпрослушивания выполните `bash voice previews` из корня проекта один раз. Команда создаст четыре примера и откажется перезаписать существующую папку `Previews`. Для чтения сами примеры не требуются. Qwen использует CPU, FP32 и четыре потока. Звук каждого фрагмента формируется целиком. При отсутствии `/usr/bin/sandbox-exec` используйте Apple Voice. Утилита не скачивает модель при запуске и не запускает сетевой сервис.

## CLI and checks / Команды и проверки

Run from the repository root. Запускайте из корня репозитория.

| Command | Purpose / Назначение |
| --- | --- |
| `bash voice output` | Run Output interactively in Terminal. Сборка и работа в Terminal. Enter выбирает показанный голос, 1–4 выбирают Qwen, 5 — Apple Voice, p1–p5 — примеры, s останавливает пример, t или t1–t5 запускают тест со звуком, q отменяет, Ctrl+C останавливает чтение. |
| `bash voice test` | Multi and shared gate tests. Синтетические тесты Multi без экрана и речи. |
| `bash voice test-output` | Selection rules and, with Python 3.9+, worker tests using mocks. Правила выбора, проверка обмена с обработчиком и создания примеров без модели, экрана и звука. |
| `bash voice test-windows` | Temporary test UI and OCR on **own windows only**, no speech. Выбор голосов, три похожих окна, смена источника и мелкий текст в четырёх вариантах. |
| `"Output/Skydive Voice Output.app/Contents/MacOS/SkydiveVoice" --detect-skydive` | **Live OCR** after building. Show a test phrase first. Немедленно проверяет настоящие окна Skydive, выводит метаданные и счётчики без текста и озвучивания. |

For a manual smoke test, display “Проверка окна” in Skydive and follow the startup steps. Repeat at another position with inverted colors. Confirm the exact phrase, then check sound and Stop. An empty OCR result with visible text is a failure.

Для ручной проверки покажите «Проверка окна» в Skydive, пройдите шаги запуска и повторите с другой позицией и обратными цветами. Сверьте текст, звук и остановку. Пустой результат при видимой надписи считается пропуском.

[License / Лицензия](../LICENSE) · [Third-party components / Сторонние компоненты](../THIRD_PARTY.md)
