#pragma once

static int manualTarget(CaptureTarget *__strong *selected) {
    int mode = ask(@"Выберите источник вручную",
        @"Можно выбрать окно любого приложения. Весь экран включает другие приложения и уведомления.",
        @"Выбрать окно", @"Весь экран…");
    if (mode == cancelChoice || stopped) return 0;
    bool display = mode == 1;
    while (!stopped) {
        @autoreleasepool {
            SCShareableContent *content = currentContent();
            if (!content) return fail(@"Не получен список источников. Проверьте разрешение записи экрана.");
            NSArray<CaptureTarget *> *items = candidates(content, display);
            NSMutableArray<NSString *> *labels = [NSMutableArray array];
            for (CaptureTarget *target in items) [labels addObject:target.label];
            NSString *detail = display
                ? @"Внимание! Может прозвучать любой текст на мониторе. Уберите личные данные и сверните Terminal."
                : @"Сверьте приложение, слой, размер и положение. "
                   "Нет нужного окна? Покажите его и обновите список.";
            if (!items.count) detail = @"Нет видимых источников. Проверьте доступ и обновите список.";
            int n = pick(display ? @"Выберите монитор" : @"Выберите окно целиком", detail, labels, true);
            if (n == refreshChoice) continue;
            if (n == cancelChoice || stopped) return 0;
            CaptureTarget *target = items[n];
            NSString *scope = display
                ? @"Будет прочитан ВЕСЬ ЭКРАН, включая посторонние окна. При сомнениях отмените."
                : @"Будет прочитано всё окно, включая надписи интерфейса.";
            int logs = ask(@"Показывать логи чтения?",
                [NSString stringWithFormat:@"%@\n%@\nОшибки видны в обоих режимах.", target.label, scope],
                @"Без логов", @"Показывать логи");
            if (logs == cancelChoice || stopped) return 0;
            verbose = logs == 1;
            *selected = target;
            return 0;
        }
    }
    return 0;
}

// Keep Cancel accessible even during a slow ScreenCaptureKit/Vision callback.
static OutputScan scanWithProgress(NSString *message) {
    if (!graphical) {
        puts(message.UTF8String);
        return findOutput();
    }
    ReadingPanel *progress __attribute__((objc_precise_lifetime)) = [ReadingPanel new];
    NSPanel *window = [[NSPanel alloc] initWithContentRect:NSMakeRect(0, 0, 424, 68)
        styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
    window.title = @"Skydive Voice · поиск окна";
    NSProgressIndicator *spinner = [[NSProgressIndicator alloc] initWithFrame:NSMakeRect(18,24,20,20)];
    spinner.style = NSProgressIndicatorStyleSpinning;
    spinner.controlSize = NSControlSizeSmall;
    NSTextField *label = [NSTextField labelWithString:message];
    label.frame = NSMakeRect(46,22,253,22);
    NSButton *cancel = [NSButton buttonWithTitle:@"Отмена" target:progress action:@selector(stopReading:)];
    cancel.frame = NSMakeRect(304,16,104,34);
    cancel.keyEquivalent = @"\033";
    for (NSView *control in @[spinner, label, cancel]) [window.contentView addSubview:control];
    [window center];
    [window makeKeyAndOrderFront:nil];
    [spinner startAnimation:nil];
    OutputScan scan = findOutput();
    [spinner stopAnimation:nil];
    [window orderOut:nil];
    cancel.target = nil;
    return scan;
}

static int selectTarget(CaptureTarget *__strong *selected) {
    int action = ask(@"Дождитесь тестового текста в Skydive",
        @"Покажите в Skydive неподвижную фразу хотя бы из шести букв. "
         "Утилита сама не создаёт это окно. Поиск проверит только окна Skydive "
         "размером с монитор. Перед чтением нужно подтвердить источник.",
        @"Найти вывод Skydive", @"Выбрать вручную…");
    if (action == cancelChoice || stopped) return 0;
    if (!CGPreflightScreenCaptureAccess())
        return fail(@"Нет доступа «Запись экрана» для этого запуска. "
                    "Проверьте раздел «Конфиденциальность и безопасность» в настройках macOS. "
                    "Для проверки без этого доступа выберите «Тестовое окно».");
    while (!stopped) {
        @autoreleasepool {
            if (action == 1) return manualTarget(selected);
            OutputScan scan = scanWithProgress(@"Проверяю окна Skydive…");
            if (stopped) return 0;
            if (scan.match) {
                NSString *confirmation = graphical ?
                    [NSString stringWithFormat:@"Проверьте фрагмент текста\n«%@»",shortLabel(scan.sample)] :
                    @"Текст совпал в двух кадрах.";
                int logs = ask(@"Найдено окно с текстом Skydive",
                    [NSString stringWithFormat:@"%@\n\n%@\n\nОставьте текст на экране до конца проверки. "
                      "Будет прочитано всё это окно.", scan.match.label, confirmation],
                    @"Начать без логов", @"Начать с логами");
                if (logs == cancelChoice || stopped) return 0;
                OutputScan next = scanWithProgress(@"Сверяю окно и тестовый текст…");
                if (!stopped && stillConfirmed(scan,next)) {
                    verbose = logs == 1;
                    *selected = next.match;
                    return 0;
                }
                scan = next;
                if (!scan.reason) scan.reason = @"Окно или текст изменились. Повторите поиск.";
            }
            if (stopped) return 0;
            action = ask(@"Ничего не выбрано",
                [NSString stringWithFormat:@"%@%@\nПокажите тестовую фразу и повторите поиск.",
                    outputReport(scan), scan.evidence.empty() ? @"" :
                    @"\nВ скобках указано число букв и цифр в двух кадрах."],
                @"Повторить поиск", @"Выбрать вручную…");
            if (action == cancelChoice) return 0;
        }
    }
    return 0;
}
