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
handlers = defs_cad + re.findall(r'^(?:static bool (?:cadDeferred|cadChannelReady)|IRAM_ATTR void (?:setFlag1|fifoGet1|setFifoTxDone1)|static (?:void|int16_t|bool) (?:resumeRf2Rx|startRf2Tx|tryClaimRf2Tx))\(.*?^}', src, re.M | re.S)
(out / 'handlers.inc').write_text('\n'.join(handlers) + '\n')
start = src.index('                    radioHal1->setFifoFullAction(fifoGet1);')
stop = src.index('\n                }', start)
(out / 'register.inc').write_text(src[start:stop] + '\n')
start = src.index('    if (radioHal1 && (config.rf1_en || rf2TxActive))')
stop = src.index('    if (config.rf1_en && radioHal1 && !rf2TxActive)', start)
(out / 'tx.inc').write_text(src[start:stop] + '\n')
