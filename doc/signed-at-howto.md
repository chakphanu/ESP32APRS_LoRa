# How to send signed AT commands over APRS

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

1. Set your own web password. With the factory password the device takes no key.
2. Open the page Signed commands at `http://<address of N0CALL-10>/app#/commands`.
3. Note the device ID.
4. Paste the `SAT1:` line into "New public key" and press "Store the key".
5. Switch on "Run signed commands".

The device that sends needs no key and no switch.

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

If you heard the device but missed the answer, the page does not offer the confirmation. Then run `confirm` without
`--tnc2` and send its line to `N0CALL-10` as a normal message without encryption.

## Other commands

A command that cannot cut the connection runs at once and needs no confirmation. It is lost after a restart unless you
add `AT+SAVECONFIG`:

```sh
tools/signed_at.py sign --key ~/aprs.key --from N0CALL-7 --to N0CALL-10 --tnc2 "AT+DIGI_EN=1" "AT+SAVECONFIG"
```

Send batches in the order in which you signed them. A key makes 1,024 signatures; `status` shows how many are left.
The full list of commands and limits is in [firmware-signed-at.md](firmware-signed-at.md).
