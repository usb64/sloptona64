#!/usr/bin/env python3
"""A free-play settings EEPROM for `m2segment --nvram DIR`: the board set to free play, as the N64 is.

    freeplay_eeprom.py PROGRAM.bin COUNTRY NEW_DIR

Upstream's tools/settings_eeprom.py (the game's own factory image, sealed with the checksum it checks at boot) has
no switch for the coin setting; its notes give the field: +10 COIN/CREDIT SETTING, 26 = free play (then 5fe130,
the credits to start, is 0). COUNTRY is 5fe5ba's value: 0 USA, 1 JPN, 2 EXPORT (+1b). Used for the title, whose
footer then reads FREEPLAY where coin play shows CREDIT n/3. ROM-derived: build/ only.
"""
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'extern',
                                'daytona-arcade-recomp', 'platform', 'dreamcast-native', 'tools'))
import settings_eeprom  # noqa: E402

COIN_SETTING, FREE_PLAY, COUNTRY = 0x10, 26, 0x1b


def main():
    if len(sys.argv) != 4 or sys.argv[2] not in ('0', '1', '2'):
        sys.exit(__doc__)
    program, country, out = sys.argv[1], int(sys.argv[2]), sys.argv[3]
    image = settings_eeprom.factory_image(open(program, 'rb').read())
    image[COUNTRY], image[COIN_SETTING] = country, FREE_PLAY
    settings_eeprom.seal(image)
    os.makedirs(out, exist_ok=True)
    with open(os.path.join(out, 'ioboard_eeprom.bin'), 'wb') as f:
        f.write(image)
    print(settings_eeprom.describe(image))


if __name__ == '__main__':
    main()
