[Português (BR)](README.md) · [English](README.en.md) · **Nederlands**

# Ontwikkelgereedschap

Deze map bevat alleen lokaal gereedschap. Je kunt de firmware ook gewoon bouwen met de submodules in `third_party/`.

## Inhoud

- `pico-sdk/` — lokale kopie van Pico SDK 2.1.1 die het bouwscript gebruikt als `PICO_SDK_PATH` niet is opgegeven.
- `RP2040_Pseudo_Atomic/` — alternatief voor atomaire bewerkingen als de submodule in `third_party/` niet is geïnitialiseerd.
- `venv/` — Python-omgeving met `py7zr` voor het uitpakken van officiële releases. **Verplaats deze niet tussen computers** vanwege de absolute paden. Je hebt deze omgeving niet nodig om UF2-bestanden te bouwen of te flashen.
- `uf2_extract.py` — zet UF2 voor analyse om in een onbewerkte flashimage.
- `uf2_patch.py` — past afzonderlijke bytes in de UF2-payload aan.
- `build_src.sh` — bouwt de broncode voor Pico 1 (RP2040) met lokaal gereedschap.

## Bouwen vanuit de broncode

```sh
tools/build_src.sh
```

Het resultaat staat in `tools/build-src/picostation_pico1.uf2`. CMakeLists accepteert een extern `PICO_SDK_PATH` en gebruikt `tools/RP2040_Pseudo_Atomic` wanneer de submodule ontbreekt. De gebruikelijke build met submodules blijft werken.

## UF2-bestanden uitlezen en aanpassen

```sh
python3 tools/uf2_extract.py firmware.uf2 -o firmware.bin
python3 tools/uf2_patch.py firmware.uf2 firmware_patched.uf2 0x4D6=10 0x34572=00bf
```

`uf2_patch.py` laat het invoerbestand intact.

## Verhuizen naar een andere computer

De mappen `build-src*` bevatten absolute paden. Verwijder ze en voer `tools/build_src.sh` opnieuw uit. Maak `venv` zo nodig lokaal opnieuw aan.

```sh
rm -rf tools/venv
python3 -m venv tools/venv
tools/venv/bin/pip install py7zr
```

Voor bestaande UF2-bestanden en patches hoef je niets lokaal te bouwen. Controleer ze met `sha256sum -c releases/SHA256SUMS`.
