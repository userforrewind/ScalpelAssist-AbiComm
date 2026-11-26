# Наведение до выстрела и ESP-лок — 2026-11-26

Сборка: `dist-preaim/`. Текущий запущенный `dist-continuous` не заменён и launcher не переключён.

Управление: центр прицела на видимую рамку ESP → T. Выбранная рамка и подпись красные. T на той же цели или вне рамок снимает лок; T на другой рамке переключает его. Лок сохраняется при отводе прицела; смерть, исчезновение/смена identity или смена actor/world снимают его. Скрытые фильтрами ESP объекты не выбираются. F8 требует ESP-лок; native sensor selection больше не подменяет выбранную цель.

Обычные снаряды: прежний runtime записи projectile velocity удалён. Новый runtime пишет только 8 байт xRotWanted/yRotWanted в собственную подтверждённую корневую Turret. Постоянное наведение после T; без мышинного ввода, без автоспуска. Существующая система управляемых ракет сохранена. Обычные боеприпасы после выстрела не корректируются.

Поддержка новой ветки ограничена подтверждённой Turret, AmmoType simulation 0 (ShotShell) и 6 (ShotBullet). Фиксированные пушки пилота, вложенные башни, ракеты СПГ-9 и прочие layout не получают неподтверждённых записей. В логе PREAIM_STATE объясняет пропуск. Это не полное сохранение прежнего набора установок.

Статические свидетельства IDA (все VA относятся к imagebase 0x140000000):
- 0x140F5E5D0: xRotWanted turret+0x27c, yRotWanted+0x280; gunStabilized+0x324. 0x140F5C2E0 потребляет их штатным приводом с ограничением скорости, фактические углы turret+0x274/+0x278.
- 0x140F63880/0x140F639F0: преобразование углов при включении/выключении стабилизации. Новый runtime выбирает world или carrier-local сферические углы соответственно флагу.
- Turret vtable RVA0x1c5ac38; AmmoType RVA0x1c866a0.
- record+24 → MuzzleState+72 → MuzzleType+104 → MagazineType+40 → AmmoType (0x1410D5FA0).
- MagazineType.initSpeed+0x84; WeaponType override+0x4f4; AmmoType.airFriction+0x3f8, coefGravity+0x400, simulation+0x498. 0x140F90DA0: override применяется к simulation6/7. Неисследованный trait modifier блокирует этот путь вместо молчаливого множителя1.

Живое read-only чтение: игра PID22352; O_MBT_04_command_F, cannon_125mm_advanced. Подтверждены Turret/AmmoType vtable и ownership; initSpeed1700, airFriction−0.0000396, coefGravity1, simulation0. PID исторический, перепроверять.

Проверки: Release x64 /W4 /WX и C# меню собраны; --self-test успешен, включая выбор перекрывающихся рамок, видимость/дальность и решение упреждения. Отдельный preaim_math_test сравнивает solver с независимым интегратором: stationary/drop/moving/drag/inherited, ошибка проверенных случаев <0.009м. Это проверка математической модели, не измеренное попадание Arma.

Ограничения: модель баллистики приближённая, без полного native атмосферного множителя. Начало выстрела приближено позицией оптики, native animated muzzle transform пока не декодирован. Работа привода при активной симуляции, реальный выстрел, красная рамка в игре и картинка второго клиента НЕ подтверждены. Ранние короткие actuator probes выполнялись без продвижения simulation tick и ничего не доказывают. Следующий запуск живого actuator-check был отклонён автоматической проверкой разрешений: blocked by policy. Диагностический режим записи удалён из итогового EXE; оставлен --preaim-check (read-only).

## Исправление привода, 2026-11-26
Лок подтверждён в игре, но wanted-only запись не обеспечила наведение. По live логам PREAIM_TRACK проходил, видимое наведение не работало. Добавлена запись ограниченного по native rates шага в текущий TurretVisualState +0x10/+0x14. IDA 0x140F128A0: carrier.simulationState+0xd8 array/+0xe0 count, выбранный root index; 0x140F54B10 возвращает leaf state. TurretVisualState vtable RVA0x1c5abf0, подтверждён live вместе с совпадением actual cached turret+0x274/+0x278. Перед записью повторно проверяются array/index/vtable/ownership/state pointers. Лог теперь содержит actual_pitch/actual_yaw/error_rad. Удалено требование совпадения camera forward с barrel: free-look не должен отключать сопровождение. Ограничение близкой camera position сохранено; muzzle origin всё ещё approximate. Release x64 и self-test успешны. Исправленный EXE перенесён в dist-preaim после штатной остановки старого клиента. Фактическое сведение/попадания пока требуют проверки после T; сетевой результат не проверен.

## Единый ESP-лок v2, 2026-11-26
Обновлён/запущен dist-preaim, ревизия2026-11-26.preaim-esp-lock-v2. F8 явно принимает ESP-лок, устранена проверка его равенства native sensor UI selection. Runtime переведён с одиночной GuideSession на существующую MultiGuideSession. Добавлено обнаружение НОВЫХ собственных Missile после обычной ЛКМ: каждому закрепляется текущий ESP-лок без нового ввода/автоспуска; до6 сеансов. Уже летящие при запуске экземпляра baseline-ятся, не переназначаются. Для native target==ESP используется native object tracking; при пустом native и подтверждённой capability — прежняя followpoint система. Native target!=ESP не переназначается и даёт ESP_MISSILE_UNAVAILABLE, F8 до выстрела отклоняет конфликт. IDA E36AB0/E3CA40 и E35430 доказывают, что scriptControlled не перекрывает непустую native object reference; raw reference write не эквивалентен native Link assignment (141040). Evidence research/esp-missile-*.json.

Preaim использует collision_entity/interpolated target pose вместо сырой текущей physics position, фильтр ускорения с прогнозом0.5с, затем coasting, ограничение80м/с² и небольшую компенсацию sample age. Старый opts origin остаётся approximate. Независимые тесты accelerating/close/clamp/NaN прошли, максимальная ошибка модели0.0085м. --self-test и C++/C# сборки успешны. Xi’an live read подтвердил controlled ROOT Turret и штатные TurretVisualState: этот путь обслуживается preaim как остальные турели, без изменения полёта пуль. По IDA fixed-gun override существует как аргумент native D03100, но стабильное per-instance поле для fixed pilot gun не найдено; shared model vectors не менялись.

Из действующего конфига установлено bullet_accuracy=43 (добавочный радиус11.4м); для проверки точности изменено на100, прочие значения сохранены. Перед заменой read-only --probe1 показал own_missiles=0. Живые попадания новой версии, авто-adoption Scalpel/танковой ATGM и отображение второго клиента ещё НЕ подтверждены.

Дополнение v2: live лог выявил ammo_speed_trait_unverified на авиационной пуле с override_speed==0. Исправлен gate: неизвестный trait блокирует только ненулевой override, т.к. native resolver при0 возвращает magazine.initSpeed без множителя. Клиент пересобран, self-test прошёл и EXE обновлён после read-only own_missiles=0.

Дополнение: обычный assist больше не сканирует летящие пули/снаряды, т.к. preaim их не использует; устранён срыв общего кадра во время очередей из-за transient ordinary collection. Scanner оставлен для явного --memory-ballistic. Сборка/self-test/замена успешны.

## Поворот турели по расчёту Scalpel, 2026-11-26
Сборка `dist-scalpel-turret/`, ревизия2026-11-26.scalpel-turret. Расчёт/lease/прогноз/коррекции ракет не менялись. После guide.step/adopt турель потребляет конечный GuideTelemetry.aim для текущего ESP-лока; выбирается новейший активный сеанс по той же цели. До появления сеанса турель смотрит на штатную aimPos выбранной цели (preview), не подменяет расчёт ракеты пушечной баллистикой. Native Missile ammo simulation4/vtableRVA0x1c666a0 проходит отдельный gate; turret follower включён при missiles=1 даже если shells/bullets выключены. Поворот ограничен прежними native углами/скоростями, ownership и state rechecks сохранены. Пушки продолжают использовать отдельный prefire solver. Ограничения корневой управляемой Turret сохраняются.

Release x64 /W4 /WX собран успешно. По просьбе дополнительные тесты и живые проверки НЕ запускались. Действующий процесс не заменялся. В новый каталог скопированы действующие меню, WebView2 DLL и esp.ini без изменения настроек.

## Плавные движения ракетной турели, 2026-11-26
Комплект dist-scalpel-smooth, ревизия2026-11-26.scalpel-turret-smooth. Только guided turret follower: реакция90мс на новый лок/станцию, экспоненциальный фильтр цели90мс, плавный разгон/торможение с ограничением ускорения, скорость до80% native maximum, deadband0.00035рад. Wanted и physical command согласованы, чтобы native привод не тянул к прежней резкой точке. Ракетная математика, point lease и обычная пушечная баллистика не изменены. Build Release x64 /W4 /WX успешен; дополнительные тесты и визуальная проверка не выполнялись. Действующий процесс пока не заменялся.
