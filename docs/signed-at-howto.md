# How to send signed AT commands over APRS

[ภาษาไทย](signed-at-howto_TH.md)

You sign AT commands on your computer. One device sends them, another device checks the signature and runs them.
Everybody can read the messages, but only your key can make them. Never send a password or a key this way.

The example uses these names. Replace them with yours.

| Name | What it is |
|---|---|
| `N0CALL-7` | The device that sends. This is its message call sign |
| `N0CALL-10` | The device that runs the commands. This is its message call sign |
| `A1B2C3D4E5F6` | The device ID of `N0CALL-10` |

You need Python 3 on Linux or macOS, a login to the web page of both devices, and messages switched on in both.
Test it first with a device that you can reach by hand.

## 1. Make a key, once

```sh
tools/signed_at.py keygen --key ~/aprs.key
tools/signed_at.py export --key ~/aprs.key
```

The second command prints one line that starts with `SAT1:`. This is the public key.
The file `aprs.key` is the private key. Keep it on this computer only and never upload it. Do not sign with a copy of it.

## 2. Prepare the device that runs the commands

1. **Change the web password first**, on the page System. Everybody knows the factory password, so with it the
   device takes no key and does not switch the function on.
2. Open the page Signed commands from the page System, or at `http://<address of N0CALL-10>/app#/commands`.
3. Note the device ID.
4. Paste the `SAT1:` line into "New public key" and press "Store the key".
5. Set "Commands by APRS message" to "Require signed".

The device that sends needs no key, and there the setting can stay "Off".

Two things set it back to "Off". After you load a settings file, select it again. After a factory reset, store the
key again too.

## 3. Sign a batch: a new frequency

```sh
tools/signed_at.py sign --key ~/aprs.key --from N0CALL-7 --to N0CALL-10 --device A1B2C3D4E5F6 --tnc2 "AT+RF_FREQ=433.900"
```

Use a frequency that you may use. The script shows what it signs and asks. Answer `y`.
It prints the number of the batch, here `000`, and 20 lines that start with `N0CALL-7>`.
The next time you can leave out `--device`.

The batch is valid for 24 hours. If the device has no time, it answers `NO CLOCK`. Then sign again with `--no-expiry`,
and read the warning that the script prints.

## 4. Send it

1. Open `http://<address of N0CALL-7>/app#/commands`.
2. Paste the 20 lines into "Batch".
3. Select the time between messages. Use 10 seconds for SF12.
4. Press "Send". With SF12 this takes about three minutes, and longer if messages are lost.

A command that can cut the connection, such as a new frequency, runs only on trial. The device first answers
`TRIAL` on the old frequency. Then it changes the frequency and has 10 minutes. Without your confirmation it
restarts with the old settings.

## 5. Check and confirm

1. When the page shows `TRIAL`, set the frequency of `N0CALL-7` to 433.900 on its Radio page. Do this within a
   minute: the next answer, `1/1 OK`, comes on the new frequency and is repeated only a few times.
2. Wait until you hear `N0CALL-10` itself on the new frequency, for example its beacon.
   The answer alone is not enough, because anybody can fake it.
3. Print the confirmation, with the number of your batch:

   ```sh
   tools/signed_at.py confirm --key ~/aprs.key 000 --tnc2
   ```

4. On the page of `N0CALL-7`, tick "I have heard the device", paste the line into "Confirmation" and press
   "Keep the new settings".
5. Wait for `CONFIRMED`. The device has now saved the new frequency.

**If you do not hear the device, do not confirm.** Wait 10 minutes and set `N0CALL-7` back to the old frequency.

If the device answers `NOT STARTED, UNSAVED SETTINGS, SEND AT+RESET`, somebody has changed a setting without a save. In the mode
"Insecure" that can be a stranger. Sign and send `AT+RESET`: it drops these changes. Then sign the trial again. Do not send
`AT+SAVECONFIG` for this, because it would keep the settings of the stranger.

If you heard the device but missed the answer, the page does not offer the confirmation. Then run `confirm` without
`--tnc2` and send its line to `N0CALL-10` as a normal message without encryption.

## Replace a lost key

Do this when the private key is gone, or when somebody else may have it. In the second case do it at once: whoever
has the key can command every device that uses it. You need the web page of each device; it cannot be done by radio.

1. Make a new key in a new file, and print its public key:

   ```sh
   tools/signed_at.py keygen --key ~/aprs-new.key
   tools/signed_at.py export --key ~/aprs-new.key
   ```

2. Store the new `SAT1:` line on the page Signed commands of every device. The old key stops working there.
3. If you cannot do this now, set "Commands by APRS message" to "Off" until you can.

A device takes 16 different keys in its life, because it remembers the used signatures of each one.

If you only change to another computer, keep the key and use `takeover`, see [signed-at.md](firmware/signed-at.md).

## Commands without a signature: Insecure

The mode "Insecure (no identity check)" runs the commands of **every** station, by radio and through APRS-IS. Call
signs can be faked, so nobody can tell who sent a command. Anybody can read and change the settings of the list
of allowed commands, and restart the device. That includes cutting it off for good, with a radio on another
frequency or sync word (`RF_...`, `RF1_...`), without APRS-IS (`IGATE_EN`) or with a long wait before each
transmission (`TX_TIMESLOT`): a device without Wi-Fi then needs somebody at the device.
These need a signature: Wi-Fi, the display switch, its brightness and its time, the radios (on or off, mode, power and
LNA), and what makes the device send more, such as every `..._INTERVAL`, `INET2RF`, `TRK_EN`, `DIGI_EN`,
`DIGI_AUTO`, `WX_EN` and `TLM0_EN`. A stranger can still make a digipeater that is on repeat more (`DIGIFILTER`), and
start a radio that is on but waits because its settings do not fit together.
Wi-Fi names, user names, servers and keys stay hidden. Use it for a short test, and set it back to "Off" or "Require signed" after that.

1. Set a web password of your own, as in step 2 above.
2. Save your settings first, also those that you have changed at the serial port. What is not saved is lost when a
   stranger restarts the device, for example a radio that you switched off or a lower power. And
   a stranger can save what you only wanted to try. A setting that you change on the web pages, at the serial port, by
   Bluetooth or MQTT ends a trial of a stranger first, so it is not undone with it.
3. Set "Commands by APRS message" to "Insecure (no identity check)" and read the question before you agree.
4. Send a normal message without encryption to the message call sign of the device. The examples show message and answer:

   | You send | The device answers |
   |---|---|
   | `AT+DIGI_BCN=1` | `1/1 OK` |
   | `AT+DIGI_BCN=1^AT+SAVECONFIG` | `2/2 OK^Configuration Saved` |
   | `AT+HTTP_PASSWORD=x` or `AT+WIFI0SSID?` | `0/1 NOT ALLOWED` |
   | `AT+DIGI_INTERVAL=60` | `0/1 NOT ALLOWED` |
   | `AT+DIGI_PATH=99^AT+SAVECONFIG` | `NOT DONE, ERR: AT+DIGI_PATH=99` |
   | `AT+RF_FREQ=433.900` | `TRIAL, CONFIRM WITH AT!7 WITHIN 10 MIN` |

5. After `TRIAL` the device changes to the new settings. Follow it, wait until you hear it, and send `AT!7` with the
   number from its answer. It answers `CONFIRMED` and has saved the settings. Without that it restarts with the old ones.

You never have to wait for the end of such a trial. "Off", any save and a firmware update on the web pages, and signed
commands that change something, end it at once, and the old settings come back. If the page shows a value of the trial, it asks you to look at the old values and
to save again. A signed trial goes on: confirm it, or restart the device.

If one command of a message fails or sets a value which the web page would refuse, nothing of the message stays, and the
answer names it. `AT+SAVECONFIG` comes last. Only `AT+RESET` may follow it. Both are the same for signed commands.

When you leave this mode, the device saves all settings in use. Other stations may have changed some of them without a
save, so look through the pages, or load a settings file that you trust. If you restart the device before you leave the mode, only
what they have saved is left.

The answer comes only once. If you miss it, send the command again as a new message. The device takes 6 messages at once and then one
every 2 minutes; it ignores the others. It saves 3 times and restarts once, and after that it answers
`NOT DONE, TRY AGAIN IN ... MIN`. After a restart by such a message, a crash, low power or deep sleep these waits begin at once,
but not after a restart that you order on the web page or an update. Signed commands and the web page have no such limit.
After a restart the device sends all its reports once more. If you have IGate, digipeater, weather and telemetry on, that is about
30 frames in ten minutes instead of 15. With SF12 and 125 kHz a frame of 60 to 100 bytes takes 2.6 to 3.9 seconds, so 30 frames
take 79 to 118 seconds of the ten minutes. If that is too much for your channel, use "Require signed".

The device warns as long as this mode is on: a red bar on the web pages, `AT!` in the top right corner of the display
(`!` on a very small one), the full text at start, and a line at the serial port every 10 minutes. The serial port also
shows each command that ran, with its sender. The warnings end when you choose another mode.
A board without a display shows them on the web pages and at the serial port. Many of these boards have UART0 off in
the factory settings, and then the serial port shows nothing until you switch UART0 on.
During a firmware update the device refuses `AT+RESET` and answers `NOT DONE, FIRMWARE UPDATE RUNS`.

## Other commands

A command that cannot cut the connection runs at once and needs no confirmation. It is lost after a restart unless you
add `AT+SAVECONFIG`:

```sh
tools/signed_at.py sign --key ~/aprs.key --from N0CALL-7 --to N0CALL-10 --tnc2 "AT+DIGI_EN=1" "AT+SAVECONFIG"
```

Send batches in the order in which you signed them. A key makes 1,024 signatures; `status` shows how many are left.
The full list of commands and limits is in [signed-at.md](firmware/signed-at.md).
