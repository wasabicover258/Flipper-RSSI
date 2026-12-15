# Third-party components

The own code of this repository is under the MIT license (`LICENSE`).
The published binaries also contain the following third-party components.

## Firmware (`dist/firmware/`, web flasher `site/files/`)

| Component | Origin | License |
|---|---|---|
| Arduino core, board package, precompiled libraries (`lib_wlan.a` and others), `km0_boot_all.bin`, `km4_boot_all.bin` | Realtek, package `realtek:AmebaD@3.1.7` from [Ameba-AIoT/ameba-arduino-d](https://github.com/Ameba-AIoT/ameba-arduino-d) | MIT (license file of the repository, © 2024 AmebaIoT) |
| `imgtool_flashloader_amebad.bin` (RAM flash loader for the download protocol) | Realtek, tool package `ameba_d_tools` 1.1.3 from the same repository | MIT (as above) |
| AmebaD SDK sources (WLAN API, `wifi_conf.h` and others) | Realtek, included in the package | Apache-2.0 (file headers, © Realtek Semiconductor Corp.) |
| FreeRTOS | included in the package | MIT |
| lwIP | included in the package | BSD-3-Clause |

The precompiled Realtek libraries have no license file of their own in the package. Here the MIT license file of
the repository they come from is applied to them. That is an assessment, not legal advice.

## Web flasher (`site/js/amebad.js`)

The UART download protocol is rebuilt after the published source
`Ameba_misc/Autoflash_patch/src/upload_image_tool.cpp` from
[Ameba-AIoT/ameba-arduino-d](https://github.com/Ameba-AIoT/ameba-arduino-d) (MIT); line references are in the code.

## Not included

- The original 5Ghost app and firmware by PINGEQUA (the firmware is not open source). For the audit
  (`docs/PHASE0_AUDIT.md`) the public repository `pingequalab/5ghost-wifi-lab` is cloned locally to `legacy/5g`;
  it is not part of this repository.
- OUI/vendor data (license unclear).

## MIT license text of ameba-arduino-d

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
