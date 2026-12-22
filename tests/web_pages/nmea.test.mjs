import assert from "node:assert/strict";
import { readFileSync } from "node:fs";

// The project has no package.json, so node would not take a .js file as a module.
const source = readFileSync(new URL("../../web/nmea.js", import.meta.url), "utf8");
const { receiver, feed, hasFix, satellites, compass, dms } = await import("data:text/javascript," + encodeURIComponent(source));

const sentence = (body) => "$" + body + "*" + [...body].reduce((a, c) => a ^ c.charCodeAt(0), 0).toString(16).padStart(2, "0");
const near = (a, b) => assert.ok(Math.abs(a - b) < 1e-6, `${a} is not ${b}`);
let r = receiver();
const say = (body, now = 1000) => assert.ok(feed(r, sentence(body), now), body);

// A published example with a known result.
assert.ok(feed(r, "$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*47", 1000));
near(r.lat, 48.1173);
near(r.lon, 11.516666667);
assert.deepEqual([r.used, r.hdop, r.alt, r.geoid, r.time], [8, 0.9, 545.4, 46.9, "123519"]);
assert.ok(feed(r, "$GPRMC,123519,A,4807.038,N,01131.000,E,022.4,084.4,230394,003.1,W*6A\r", 2000));
assert.deepEqual([r.knots, r.course, r.talker], [22.4, 84.4, "GP"]);

// The fix ends with the sentence that says so, or when the receiver is silent.
assert.ok(hasFix(r, 11999) && !hasFix(r, 12000));
say("GPRMC,123520,V,,,,,,,230326,,,N", 3000);
assert.ok(!hasFix(r, 3000) && r.date === "2026-03-23");
say("GNGGA,123521,3352.0,S,07030.0,W,1,05,,,M,,M,,", 4000);
near(r.lat, -33.866666667);
near(r.lon, -70.5);
assert.ok(hasFix(r, 4000) && r.alt === null && r.hdop === null);
say("GNGGA,123522,,,,,0,00,99.99,,,,,,", 5000);
assert.ok(!hasFix(r, 5000) && r.used === 0);

// Damaged and foreign lines change nothing.
const before = [r.good, r.lat];
for (const line of ["", "$GPGGA,1", "hello*00", "$GPGGA,123519,4807.038,N*00", "$*zz"]) assert.ok(!feed(r, line, 1));
assert.deepEqual([r.good, r.lat, r.bad], [...before, 2]);
say("GPconstructor,1");
say("PMTK010,001");
assert.equal(r.kinds.get("PMTK010"), 1);

say("GNGSA,A,3,05,13,,,,,,,,,,,1.42,0.85,1.14");
say("GNGST,123519,18,,,,3.0,4.0,2.4");
assert.deepEqual([r.mode, r.pdop, r.vdop, r.error], ["3D", 1.42, 1.14, 5]);

// Two signals of the same satellites count once, with the stronger value.
r = receiver();
say("GPGSV,2,1,05,05,45,123,42,13,60,045,38,15,30,210,33,18,22,310,,1");
assert.deepEqual(satellites(r), { view: 5, rows: [], best: null, average: null }); // the series is not complete
say("GPGSV,2,2,05,20,12,080,18,1");
say("GPGSV,1,1,01,13,60,045,44,6");
say("GLGSV,1,1,01,68,50,010,35");
assert.deepEqual(satellites(r), { view: 6, rows: [["G13", 44], ["G05", 42], ["R68", 35], ["G15", 33], ["G20", 18], ["G18", 0]], best: 44, average: 34 });
say("GPGSV,1,1,00,1");
say("GPGSV,1,1,00,6");
assert.deepEqual(satellites(r), { view: 1, rows: [["R68", 35]], best: 35, average: 35 });
say("GAGSV,2,2,05,01,,,30"); // the first half was lost
assert.equal(satellites(r).rows.length, 1);

assert.deepEqual([0, 11, 47.5, 348, 349, 360].map(compass), ["N", "N", "NE", "NNW", "N", "N"]);
assert.equal(dms(13.756309, "N", "S"), "13\u00b045'22.7\"N");
assert.equal(dms(-0.99999999, "E", "W"), "1\u00b000'00.0\"W");
console.log("NMEA reading passed");
