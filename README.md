# Skydive Voice

**Озвучивание текста из Skydive и других окон на Mac** · [English](#english)

Skydive Voice следит за текстом в выбранном окне и читает новые фрагменты вслух. Распознавание и синтез работают на Mac. В версии **MLX 1.4** голос Qwen начинает читать, пока остальная часть фразы ещё генерируется.

[Начать](#русский)　·　[Настроить Qwen](MLX/README.md#настройка-qwen)　·　[Если нет звука](MLX/README.md#если-что-то-не-работает)　·　[Все режимы](#какую-версию-открыть)

## Русский

### Первый запуск за три шага

1. **Скачайте исходники.** Нажмите **Code → Download ZIP** на GitHub и распакуйте архив целиком. Для сборки нужны macOS 14.4+ и настроенные Apple Command Line Tools или Xcode. Если у вас уже есть приложение, переходите к шагу 3.
2. **Соберите приложение.** В Finder откройте папку **MLX** и дважды нажмите **Build.command**. Дождитесь сообщения «Готово». В той же папке появится **Skydive Voice MLX.app**. [Как собрать через Terminal](MLX/README.md#сборка).
3. **Проверьте звук.** Откройте приложение, отметьте **Apple Voice** и нажмите **Тестовое окно**. Должно прозвучать «Проверка звука». Закройте сообщение о результате и снова откройте приложение.

> [!TIP]
> Apple Voice уже есть в macOS. Для четырёх голосов Qwen на GPU выполните [однократную настройку MLX Audio](MLX/README.md#настройка-qwen). Если у вас есть модель от Output 1.2, её можно использовать повторно.

### Как включить чтение из Skydive

Для работы с чужим окном добавьте **Skydive Voice MLX.app** в **Системные настройки → Конфиденциальность и безопасность → Запись экрана и системного аудио**. В некоторых версиях macOS раздел называется «Запись экрана». Закройте и заново откройте приложение.

![Выберите голос, нажмите «Выбрать источник…», покажите фразу в Skydive, нажмите «Найти вывод Skydive», сверьте текст и нажмите «Начать с логами».](MLX/guide.svg)

1. Отметьте кружок рядом с **Qwen · Sohee** или **Apple Voice**. Нажмите **Выбрать источник…**
2. Оставьте в Skydive неподвижную строку, например «Проверка окна». Нажмите **Найти вывод Skydive**.
3. Сверьте фрагмент в диалоге. Если текст верный, нажмите **Начать с логами** и дождитесь повторной проверки. Затем продолжайте работать в Skydive.

**Чтобы закончить, нажмите «Стоп».** Если автоматический поиск не сработал, нажмите **Выбрать вручную… → Выбрать окно**. [Подробно о кнопках и разрешениях](MLX/README.md#чтение-из-окна).

> [!IMPORTANT]
> Читается всё выбранное окно. Режим «Весь экран…» может озвучить уведомления и текст из других приложений. Для чтения только части окна выберите Multi.

### Какую версию открыть

| Что нужно | Режим | Что открыть в Finder |
| --- | --- | --- |
| Слушать Skydive через Apple Voice или потоковую Qwen на Apple Silicon | **[MLX 1.4](MLX/README.md)** | `MLX/Build.command` → `Skydive Voice MLX.app` |
| Сохранить прежнюю Qwen на CPU или Apple Voice | [Output 1.2](Output/README.md#русский) | `Output/Build.command` → `Skydive Voice Output.app` |
| Выделить прямоугольник в окне, выбрать системные голоса по языкам | [Multi](MULTI.md#русский) | `Launch.command` в корне проекта |

**Пример чтения**　`Встреча в 15:30, кабинет 24.` → «Встреча в пятнадцать часов тридцать минут, кабинет двадцать четыре». [Как работают числа, буфер и паузы](MLX/README.md#как-работает-чтение).

---

## English

Skydive Voice is an unofficial macOS reader for changing text in Skydive and other windows. It recognizes and speaks text locally. The interface is in Russian. The labels below match the buttons you will see.

1. Choose **Code → Download ZIP** and extract the entire project. On macOS 14.4+ with Apple Command Line Tools or Xcode configured, double-click **MLX/Build.command**. Open **Skydive Voice MLX.app** in the same folder.
2. Select **Apple Voice → Тестовое окно** to hear a test without access to other windows. Reopen the app afterwards. For streaming Qwen on Apple Silicon, follow the [MLX setup guide](MLX/README.md#english).
3. For other windows, grant the built app Screen Recording access under **System Settings → Privacy & Security** and reopen it. Pick a voice and click **Выбрать источник…** (choose source).
4. Keep a phrase such as “Testing the window” visible in Skydive. Click **Найти вывод Skydive** (find output). Verify the text, then click **Начать с логами** (start with logs). Keep the phrase in place until the second check finishes. Click **Стоп** to stop.

Use **Выбрать вручную… → Выбрать окно** for manual selection. The reader speaks the whole window. Full-display mode can read private notifications. For a specific region and system voice routing use [Multi](MULTI.md#english). For CPU-based Qwen use [Output 1.2](Output/README.md#english).

---

[MIT](LICENSE) · [Сторонние компоненты / Third-party components](THIRD_PARTY.md) · [Наверх ↑](#skydive-voice)

Независимый проект. Приложение Skydive, модели, библиотеки и записи голосов поставляются отдельно.
