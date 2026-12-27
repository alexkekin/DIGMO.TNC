# Инструкция по обновлению прошивки и настройке BM78SPPS5MC2 (DIGMO.TNC)

В этой папке собраны официальные файлы Microchip (прошивки, `UI Tool`, документация) для обновления и настройки Bluetooth-модуля **BM78SPPS5MC2-0006AA** прямо через порт **USB-C платы DIGMO.TNC** — **внешние переходники USB-UART и физические перемычки не нужны**.

## Скачанные файлы

| Файл | Описание |
|---|---|
| `IS1678_BM78_Firmware_v1.39.zip` | **Актуальная** прошивка Flash для BM78 / IS1678 (**v1.39**) |
| `BM78SPPx5MC2-IS1678SM_Firmware_1.38.zip` | Заводская прошивка Flash для `BM78SPPS5MC2-0006AA` (**v1.38**, для отката/справки) |
| `IS1678_UI_Tool.zip` | Утилита Microchip **UI Tool** для редактирования и записи таблицы EEPROM |
| `IS1678_UITool_UserGuide.pdf` | Официальное руководство по UI Tool |
| `BM78-EEPROM-Upgrade-Protocol-DS00004307.pdf` | AN4307 — протокол обновления EEPROM BM78 |
| `BM78-Bluetooth-Dual-Mode-Module-DS60001380.pdf` | Datasheet модуля BM78 Dual-Mode Bluetooth |

> Источник: [страница BM78 на Microchip](https://www.microchip.com/en-us/product/BM78) и [страница IS1678](https://www.microchip.com/en-us/product/IS1678).

---

## Что нужно перед началом

1. ПК с **Windows** (утилиты Microchip для прошивки и настройки работают под Windows).
2. Плата **DIGMO.TNC** с прошивкой STM32 **v2.3.0** или новее.
3. Утилита `digmo.exe` из `software/utils/bin/windows/digmo.exe`.
4. Распакуйте архивы `IS1678_BM78_Firmware_v1.39.zip` и `IS1678_UI_Tool.zip` в отдельные папки.

Проверьте, что плата видит модуль `BM78`:

```powershell
..\..\software\utils\bin\windows\digmo.exe bt status
```

Ожидаемый вывод:
```text
present    yes
enabled    yes
connected  no
mode       app
```

---

## Шаг 1 — Обновление прошивки Flash (v1.39)

> Примечание: модуль `BM78SPPS5MC2-0006AA` с завода идёт с **FW 1.38**. Обновлять до **v1.39** стоит ради актуальных исправлений.

1. Переведите плату в **режим моста Write Flash**:
   ```powershell
   ..\..\software\utils\bin\windows\digmo.exe bt bridge flash
   ```
   STM32 автоматически выставит strap-пины (`SW_BTN=H`, `P2_0=L`, `P2_4=L`, `EAN=H`), перезагрузит `BM78` и откроет прозрачный мост `USB-CDC ↔ UART` на скорости **`115200 8N1` БЕЗ аппаратного контроля потока (`RTS/CTS` отключён)**.  
   Синий светодиод **`LED5 (BT)`** начнёт **быстро мигать** (100 мс вкл / 100 мс выкл).

2. Откройте распакованную папку **`IS1678_BM78_Firmware_v1.39`** и запустите **`Tools\ISBT_Flash_Update_3.0.0.21\isbtflash.exe`**.

3. В `isbtflash.exe`:
   - Выберите **COM-порт** модема DIGMO.TNC (тот же порт, с которым работает `digmo.exe`).
   - Установите **скорость (Baud Rate): `115200`**.
   - Укажите файлы образа из **`Firmware Image Files\Firmware Files\IS1678_DUAL_SPP_SHADOW.H00`** (`.H00`–`.H04`).
   - Нажмите **Connect** / **Update** (Write Flash).

4. Дождитесь окончания записи (**100% / Pass / Success**).  
   **Не отключайте USB и питание во время прошивки Flash!**

5. **Перезагрузите или переподключите питание платы**, чтобы выйти из режима моста.  
   *(Закрытие/повторное открытие COM-порта утилитой Microchip не сбрасывает мост — возврат в рабочий режим `APP` происходит только по сбросу/перезапуску питания.)*

---

## Шаг 2 — Настройка EEPROM (обязательно для работы KISS)

1. Переведите плату в **режим моста Test / Write EEPROM**:
   ```powershell
   ..\..\software\utils\bin\windows\digmo.exe bt bridge eeprom
   ```
   STM32 выставит `SW_BTN=H`, `P2_0=L`, `P2_4=H`, `EAN=L`, перезагрузит `BM78` и откроет прозрачный мост **`115200 8N1` БЕЗ `RTS/CTS`**.  
   Синий светодиод **`LED5 (BT)`** быстро мигает (100 мс).

2. Запустите свежий **`Tools\IS1678SM_UI_Tool v100.131\IS1678SM_UI_Tool v100.131.exe`** из архива **`IS1678_BM78_Firmware_v1.39.zip`** (либо `IS1678S_151_UI_Tool v100.108.exe` из `IS1678_UI_Tool.zip`; скриншоты есть в `IS1678_UITool_UserGuide.pdf`). Для записи сгенерированной таблицы в модуль через COM-порт используйте **`EEPROM_Tool.exe`** из той же папки.

3. Задайте следующие параметры для **DIGMO.TNC**:
   - **Device Name:** например, `DIGMO.TNC`
   - **Operation Mode:** **Dual-Mode (BR/EDR SPP + BLE)**, режим **Transparent UART** *(не Auto/Manual Pattern Test)*
   - **UART Baud Rate:** **`115200`** (8N1)
   - **Hardware Flow Control (`RTS/CTS`):** **Enabled / Вкл** *(используется в рабочем режиме `APP` через `USART3`)*
   - **Pairing / PIN:** по желанию (под ваше приложение на телефоне: APRSdroid, WoAD, APRS.fi, RadioMail и т.д.)
   - **Low Power / Deep Sleep:** **Disabled / Выкл** (модуль должен быть постоянно на связи при поданном питании)

4. Выберите **COM-порт DIGMO.TNC** (`115200`), нажмите **Write** для записи таблицы в EEPROM и дождитесь подтверждения.

5. **Перезагрузите или переподключите питание платы**, чтобы выйти из режима моста.

---

## Шаг 3 — Проверка работы

После перезагрузки плата сама запускает `BM78` в рабочем режиме **`APP`** (`115200 8N1`, с `RTS/CTS`):

```powershell
..\..\software\utils\bin\windows\digmo.exe bt status
```

- **Ожидание подключения (`Standby`):** синий `LED5 (BT)` мигает **редко** (200 мс вкл раз в 2 с).
- **Подключено (SPP или BLE):** синий `LED5 (BT)` горит **постоянно** (быстро подмигивает при обмене данными).
- **Выключено (`digmo set bt=off` + `digmo save`):** `LED5 (BT)` **не горит**.

---

## Возможные проблемы

| Симптом | Причина / решение |
|---|---|
| `digmo bt bridge` отвечает `refused` | Модуль `BM78` не установлен или не прошло автоопределение на `PB11`. Проверьте питание `+4V0_BT` (`U1`) и пайку `U3`. |
| Утилита прошивки / UI Tool не подключается | Неверный COM-порт или порт занят другой программой. Убедитесь, что `LED5` быстро мигает (100 мс) и выбрана скорость `115200`. |
| Телефон подключается, но KISS-кадры не ходят | В UI Tool проверьте: включён **Transparent UART**, **Baud Rate = `115200`**, **HW Flow Control (`RTS/CTS`) = Enabled**. |
| Плата «застряла» в режиме моста | Просто переподключите USB-C или нажмите кнопку сброса на модуле WeAct. |
