#!/usr/bin/env python3
"""Quita del Mod Menu (base v0.2) todo lo que toca los FPS del juego. LenonART, Todo en UNO v4.

Uso: python3 quitar_rendimiento.py LeonidaEditado.elf menu.elf

El editor borra la fila "Modo 60 FPS"; aqui se borra lo que hay detras:
 - cargador: el bucle que cambia cuatro sitios del codigo del juego (lo hacia siempre, con la opcion apagada tambien)
   y la tabla con esos sitios;
 - menu: el bloque que escribe el limite de fotogramas y los tiempos por fotograma.
Cada sitio se comprueba antes de tocarlo: con otro binario no se escribe nada."""
import struct
import sys

LOADER = 0x4000             # direccion 0 del codigo del cargador, en el archivo
RODATA = 0x10000 - 0xC000   # lo mismo para sus datos
MENU = 0x12180 + 0x4000     # direccion 0 del codigo del menu, en el archivo
TABLE = 0xCA60
SITES = ((0x4373EF3, 8), (0x45EC831, 8), (0x4373E51, 6), (0x44D2BE1, 7))


def cut(data, base, start, end, before, after):
    """El codigo de start a end desaparece: un salto a end y el resto relleno con int3."""
    if data[base + start:base + start + len(before)] != before or data[base + end:base + end + len(after)] != after:
        sys.exit(f"El codigo de {start:#x} no es el esperado: no se escribe nada.")
    jump = b"\xE9" + struct.pack("<i", end - start - 5)
    data[base + start:base + end] = jump.ljust(end - start, b"\xCC")


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    with open(sys.argv[1], "rb") as f:
        data = bytearray(f.read())
    if len(data) != 1061400:
        sys.exit("El archivo no tiene el tamano de un LeonidaEditado.elf.")
    # mov edi,[PID] / lea rdx,[rbp-94h] / mov esi,0E086F00h ... hasta el aviso "open: R3 + Right"
    cut(data, LOADER, 0x9629, 0x97CA, bytes.fromhex("8b3d09330f00488d956cffffffbe006f080e"), bytes.fromhex("488d3d"))
    for i, (site, size) in enumerate(SITES):
        at = RODATA + TABLE + 40 * i
        if struct.unpack_from("<QI", data, at) != (site, size):
            sys.exit(f"La tabla del modo 60 FPS no tiene {site:#x}: no se escribe nada.")
        data[at:at + 12] = bytes(12)
    # mov eax,[opcion] / cmp eax,[opcion anterior] ... hasta la funcion siguiente
    cut(data, MENU, 0x1734E, 0x173D6, bytes.fromhex("8b05a4970d003b05fae80d00740e"), bytes.fromhex("833ddb5b0c0000"))
    # el cargador habla con el lanzador (src/svc/menu_dbg.c, puerto 745) y no con ps5debug (744)
    at = LOADER + 0x8A0E
    if data[at:at + 9] != bytes.fromhex("66c78502fcffff02e8"):
        sys.exit("El puerto del cargador no es el esperado: no se escribe nada.")
    data[at + 8] = 0xE9
    with open(sys.argv[2], "wb") as f:
        f.write(data)
    print(f"Creado {sys.argv[2]} ({len(data):,} bytes), sin modo 60 FPS.")


if __name__ == "__main__":
    main()
