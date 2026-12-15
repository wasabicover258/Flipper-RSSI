# Fremdbestandteile

Der eigene Code dieses Repositorys steht unter der MIT-Lizenz (`LICENSE`).
Die veröffentlichten Binärdateien enthalten zusätzlich folgende Fremdbestandteile.

## Firmware (`dist/firmware/`, Web-Flasher `site/files/`)

| Bestandteil | Herkunft | Lizenz |
|---|---|---|
| Arduino-Kern, Board-Paket, vorkompilierte Bibliotheken (`lib_wlan.a` u. a.), `km0_boot_all.bin`, `km4_boot_all.bin` | Realtek, Paket `realtek:AmebaD@3.1.7` aus [Ameba-AIoT/ameba-arduino-d](https://github.com/Ameba-AIoT/ameba-arduino-d) | MIT (Lizenzdatei des Repositorys, © 2024 AmebaIoT) |
| `imgtool_flashloader_amebad.bin` (RAM-Flashloader für das Download-Protokoll) | Realtek, Werkzeugpaket `ameba_d_tools` 1.1.3 aus demselben Repository | MIT (wie oben) |
| AmebaD-SDK-Quellen (WLAN-API, `wifi_conf.h` u. a.) | Realtek, im Paket enthalten | Apache-2.0 (Dateiköpfe, © Realtek Semiconductor Corp.) |
| FreeRTOS | im Paket enthalten | MIT |
| lwIP | im Paket enthalten | BSD-3-Clause |

Die vorkompilierten Realtek-Bibliotheken haben im Paket keine eigene Lizenzdatei. Für sie gilt hier die
MIT-Lizenzdatei des Repositorys, aus dem sie stammen. Das ist eine Einschätzung, keine Rechtsberatung.

## Web-Flasher (`site/js/amebad.js`)

Das UART-Download-Protokoll ist nach der veröffentlichten Quelle
`Ameba_misc/Autoflash_patch/src/upload_image_tool.cpp` aus
[Ameba-AIoT/ameba-arduino-d](https://github.com/Ameba-AIoT/ameba-arduino-d) (MIT) nachgebaut; Zeilenverweise stehen im Code.

## Nicht enthalten

- Die Original-5Ghost-App und -Firmware von PINGEQUA (die Firmware ist nicht quelloffen). Für das Audit
  (`docs/PHASE0_AUDIT.md`) wird das öffentliche Repository `pingequalab/5ghost-wifi-lab` lokal nach `legacy/5g`
  geklont; es ist nicht Teil dieses Repositorys.
- OUI-/Herstellerdaten (Lizenz ungeklärt).

## MIT-Lizenztext von ameba-arduino-d

```
MIT License

Copyright (c) 2024 AmebaIoT

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## FreeRTOS (MIT)

```
Copyright (C) 2019 Amazon.com, Inc. or its affiliates.  All Rights Reserved.

Permission is hereby granted, free of charge, to any person obtaining a copy of
this software and associated documentation files (the "Software"), to deal in
the Software without restriction, including without limitation the rights to
use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of
the Software, and to permit persons to whom the Software is furnished to do so,
subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS
FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR
COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER
IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN
CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
```

## lwIP (BSD-3-Clause)

```
Copyright (c) 2001-2004 Swedish Institute of Computer Science.
All rights reserved.

Redistribution and use in source and binary forms, with or without modification,
are permitted provided that the following conditions are met:

1. Redistributions of source code must retain the above copyright notice,
   this list of conditions and the following disclaimer.
2. Redistributions in binary form must reproduce the above copyright notice,
   this list of conditions and the following disclaimer in the documentation
   and/or other materials provided with the distribution.
3. The name of the author may not be used to endorse or promote products
   derived from this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE AUTHOR ``AS IS'' AND ANY EXPRESS OR IMPLIED
WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF
MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT
SHALL THE AUTHOR BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT
OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING
IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY
OF SUCH DAMAGE.
```
