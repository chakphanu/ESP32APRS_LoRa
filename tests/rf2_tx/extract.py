"""Run RF2 IRQ setup and the transmit part of the production poll loop offline."""
from pathlib import Path
import re
import sys

root = Path(__file__).resolve().parents[2]
out = Path(sys.argv[1])
lib = root / 'lib/LibAPRS_LoRa'
src = (lib / 'LibAPRS.cpp').read_text()
config = (root / 'include/config.h').read_text()
sx = (root / 'lib/RadioLib/src/modules/SX127x/SX127x.h').read_text()
defs = re.findall(r'^#define RF_(?:SX\w+|MODE_\w+) .*', config, re.M)
defs += re.findall(r'^#define RADIOLIB_SX127X_MAX_PACKET_LENGTH_FSK .*', sx, re.M)
(out / 'modes.inc').write_text('\n'.join(defs) + '\n')
slot = (lib / 'RadioSlot.hpp').read_text()
start = slot.index('    static bool isSX127x')
stop = slot.index('    void clear()', start)
slot_methods = slot[start:stop]
extra = re.search(r'    void attachFifoTxDone\(.*?^    }', slot, re.M | re.S)
if extra:
    slot_methods += extra.group(0)
(out / 'slot.inc').write_text(slot_methods + '\n')
defs_cad = re.findall(r'^#define CAD_.*', src, re.M)
handlers = defs_cad + re.findall(r'^(?:static bool cadChannelReady|IRAM_ATTR void (?:setFlag1|fifoGet1|setFifoTxDone1)|static (?:void|int16_t|bool) (?:resumeRf2Rx|startRf2Tx|tryClaimRf2Tx))\(.*?^}', src, re.M | re.S)
(out / 'handlers.inc').write_text('\n'.join(handlers) + '\n')
# The FIFO registration of the shared init path, applied to the RF2 slot.
start = src.index('hal->setFifoFullAction(s.onFifo);')
stop = src.index('\n', src.index('hal->fixedPacketLengthMode(0);', start))
(out / 'register.inc').write_text(src[start:stop] + '\n')
tx = re.search(r'^static bool pollRf2Tx\(\).*?^}', src, re.M | re.S)
(out / 'tx.inc').write_text(tx.group(0) + '\n')
