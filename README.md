# ESP32 Mosaic Adventures

Apps para el [ESP-Mosaico](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32s31/esp-mosaico/user_guide.html) de Espressif, creadas entre Claude y yo.

## Apps

| App | Qué hace | Estado |
|---|---|---|
| Afinador | Afinador cromático para guitarra y bajo, con el micrófono de la placa | En diseño |
| Despertar la Mac | Detecta que me acerco, me reconoce con la cámara y despierta la Mac por USB | Idea |

## Hardware

- **Placa:** ESP-Mosaico (ESP32-S31), pantalla táctil de 480 × 480, micrófono, bocina y vibración.
- **Módulo de cámara:** solo funciona en la ranura izquierda.
- **Módulo de interacción:** sensor de movimiento (PIR), luz, LED y botones. Va en cualquiera de las dos ranuras.

Conecta y quita los módulos con la placa apagada.

## Estructura

| Ruta | Contenido |
|---|---|
| `projects/` | Las apps, una carpeta por cada una (todavía no hay ninguna) |
| `mosaico.py` | Comando para crear, simular e instalar apps |
| `.mosaico.json` | Configuración que lee ese comando |
| `submodule/esp-mosaico-utils` | [Herramientas de Espressif](https://github.com/esp-mosaico/esp-mosaico-utils) |
| `submodule/esp-mosaico-bsp` | [Código base de la placa](https://github.com/esp-mosaico/esp-mosaico-bsp) |

Los submódulos son enlaces a una versión exacta del código de Espressif, que conserva sus propias licencias.

## Preparar el proyecto

Necesitas Git 2.28 y Python 3.10, o versiones más nuevas.

```sh
git clone --recurse-submodules https://github.com/igmarin/esp32-mosaic-adventures.git
cd esp32-mosaic-adventures
python3 mosaico.py doctor
```

`doctor` dice qué falta instalar. Para compilar también se necesita ESP-IDF; las instrucciones se agregarán con la primera app.

## Si la placa no arranca

1. Apágala y conéctala a la computadora con un cable USB de datos.
2. Mantén presionado **BOOT** (a la izquierda del USB-C), presiona **POWER** una vez y suelta **BOOT**.
3. Abre el [actualizador oficial](https://mosaico.espressif.com/firmware-update/), conecta la placa e instala la versión recomendada de Vibe Mode. Puede borrar los datos de la placa.
4. Cuando termine, presiona **POWER** para encenderla.

## Claves y datos privados

Este repositorio es público. Las claves de Wi-Fi, los archivos `.env` y las fotos o datos de reconocimiento facial no se suben.

## Licencia

[MIT](LICENSE)
