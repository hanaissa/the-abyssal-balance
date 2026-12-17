# Pin mapping

GPIO assignments match `include/AppConfig.h`. Physical pins refer to the original
Pico's 40-pin header, with USB at the top. The USB webcam connects to the laptop and uses no Pico GPIOs.

| Component | Pico GPIO | Physical pin |
|---|---|---|
| Fill pump ENA | GP8 | 11 |
| Drain pump ENB | GP9 | 12 |
| LCD SDA | GP10 (I2C1) | 14 |
| LCD SCL | GP11 (I2C1) | 15 |
| Submit button | GP14 | 19 |
| Reset button | GP15 | 20 |
| RC522 MISO / NSS / SCK / MOSI / RST | GP16 / GP17 / GP18 / GP19 / GP20 | 21 / 22 / 24 / 25 / 26 |
| Water sensor + (switched power) | GP2 | 4 |
| UV LED driver control | GP22 | 29 |
| Potentiometer | GP26 (ADC0) | 31 |
| Water level sensor signal (S) | GP28 (ADC2) | 34 |

## Two fixed-direction pumps on one L298N

One pump always fills; the other always drains. Each bridge channel needs only
one Pico enable/PWM signal because its direction inputs are held at fixed levels:

| L298N connection | Wiring |
|---|---|
| ENA | GP8, physical pin 11; remove the ENA jumper |
| ENB | GP9, physical pin 12; remove the ENB jumper |
| IN1 and IN3 | Fixed logic HIGH (Pico 3V3 OUT can provide a valid L298 logic HIGH) |
| IN2 and IN4 | Common GND |
| OUT1 / OUT2 | Fill pump |
| OUT3 / OUT4 | Drain pump |

Use a motor supply rated for the pumps and provide the L298N logic supply as
specified by the actual module. Do not power pumps from Pico GPIO or 3V3 OUT.
Connect the motor-driver and Pico grounds. A 10 kohm pull-down on each enable
keeps the corresponding pump disabled while the Pico pins are unconfigured.
If a pump runs in the wrong direction, disconnect power and reverse that pump's
output leads. Never enable both pumps together in the eventual driver.

The Pico motor driver uses the two enables for PWM and stop. Keep pump power
off during sensor-only tests and the initial [enable signal check](MasterContext.md#motor-verification).

## LCD, laptop webcam, and other connections

- The LCD owns I2C1 on GP10/GP11 at address 0x27. Its connections are unchanged.
- Keep Pico-side I2C at 3.3V. A 5V LCD backpack with 5V pull-ups needs the
  existing bidirectional level shifter; verify the actual module requirements.
- The USB webcam connects directly to the laptop. No OV7670 data, XCLK, PCLK,
  synchronization, or SCCB pins are assigned or initialized by production.
- GP28 is exclusively the water sensor signal (ADC2); potentiometer is GP26/ADC0.
- Pico USB serial carries webcam requests and validated OCR text only.
- Each button connects its assigned GPIO to GND when pressed. The button driver
  enables internal pull-ups; no button VCC connection is needed.
- The UV LED GPIO is a driver-control signal, not a power output for a UV lamp.
- RUN is the hardware reset input, not an available GPIO. GND pins are not GPIOs.

Reference: [L298 data sheet](https://www.st.com/resource/en/datasheet/l298.pdf).
