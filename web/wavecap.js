/* wavecap.js: turns a recording of a held note into the harmonic record the FM-2000 stores for one DWGS wave.  Plain functions, no DOM: used by waves.html and by the node tests.
 * Steps: find the pitch from the harmonic peaks, measure amplitude and phase of each harmonic over whole cycles, divide by the recording chain's response (measured on a saw),
 * keep the harmonics above the noise, pack them as 8-bit amplitude and phase codes. */
(function (root) {
  'use strict';
  var MAXH = 100, PAYLOAD = 3 + 2 * MAXH;

  function fftInPlace(re, im) {   /* radix-2, n a power of two */
    var n = re.length, j = 0, i, k, t;
    for (i = 1; i < n; i++) { var bit = n >> 1; for (; j & bit; bit >>= 1) j ^= bit; j ^= bit; if (i < j) { t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; } }
    for (var len = 2; len <= n; len <<= 1) {
      var ang = -2 * Math.PI / len, wr = Math.cos(ang), wi = Math.sin(ang);
      for (i = 0; i < n; i += len) {
        var cr = 1, ci = 0;
        for (k = 0; k < len / 2; k++) {
          var ur = re[i + k], ui = im[i + k], xr = re[i + k + len / 2], xi = im[i + k + len / 2];
          var vr = xr * cr - xi * ci, vi = xr * ci + xi * cr;
          re[i + k] = ur + vr; im[i + k] = ui + vi; re[i + k + len / 2] = ur - vr; im[i + k + len / 2] = ui - vi;
          var nr = cr * wr - ci * wi; ci = cr * wi + ci * wr; cr = nr;
        }
      }
    }
  }

  /* x: Float32Array (mono), sr: sample rate, fNom: expected pitch in Hz.  Returns the pitch in Hz (or 0). */
  function estimateF0(x, sr, fNom) {
    var N = 1; while (N < x.length) N <<= 1; N = Math.min(N, 1 << 17);
    var re = new Float64Array(N), im = new Float64Array(N), L = Math.min(x.length, N);
    for (var i = 0; i < L; i++) re[i] = x[i] * (0.5 - 0.5 * Math.cos(2 * Math.PI * i / (L - 1)));
    fftInPlace(re, im);
    var mag = new Float64Array(N / 2); for (i = 0; i < N / 2; i++) mag[i] = Math.hypot(re[i], im[i]);
    var bw = sr / N, ks = [], fk = [], wk = [];
    var k0 = 0, best = -1;   /* coarse: the best pitch among +-6 % of the nominal, scored by the energy at the first 12 harmonics */
    for (var c = -60; c <= 60; c++) {
      var f = fNom * (1 + c / 1000), s = 0;
      for (var k = 1; k <= 12; k++) { var b = Math.round(k * f / bw); if (b < N / 2 - 2) s += Math.max(mag[b - 1], mag[b], mag[b + 1]); }
      if (s > best) { best = s; k0 = f; }
    }
    if (best <= 0) return 0;
    var f0 = k0;
    for (var pass = 0; pass < 3; pass++) {   /* refine with the interpolated peaks of every harmonic that stands out */
      ks.length = 0; fk.length = 0; wk.length = 0;
      for (var h = 1; h <= MAXH; h++) {
        var fh = h * f0; if (fh > 0.45 * sr) break;
        var bc = Math.round(fh / bw), bb = bc, mb = 0;
        for (var d = -2; d <= 2; d++) if (mag[bc + d] > mb) { mb = mag[bc + d]; bb = bc + d; }
        if (mb <= 0 || bb < 1 || bb >= N / 2 - 1) continue;
        var a = Math.log(mag[bb - 1] + 1e-30), b2 = Math.log(mb), c2 = Math.log(mag[bb + 1] + 1e-30), den = a - 2 * b2 + c2;
        var off = den < 0 ? 0.5 * (a - c2) / den : 0;
        if (Math.abs(bb + off - fh / bw) > 1.5) continue;
        ks.push(h); fk.push((bb + off) * bw); wk.push(mb * mb);
      }
      var num = 0, dn = 0; for (i = 0; i < ks.length; i++) { num += wk[i] * ks[i] * fk[i]; dn += wk[i] * ks[i] * ks[i]; }
      if (dn <= 0) break; f0 = num / dn;
    }
    return f0;
  }

  /* Complex harmonic coefficients: peak amplitude and phase of cos(2 pi k f0 t + phi), k = 1..nmax, over a whole number of cycles (Hann taper). */
  function harmonics(x, sr, f0, nmax) {
    var cyc = Math.floor(x.length * f0 / sr), L = Math.floor(cyc * sr / f0);
    var re = new Float64Array(nmax + 1), im = new Float64Array(nmax + 1), wsum = 0, i, k;
    var w = new Float64Array(L); for (i = 0; i < L; i++) { w[i] = 0.5 - 0.5 * Math.cos(2 * Math.PI * (i + 0.5) / L); wsum += w[i]; }
    for (k = 1; k <= nmax; k++) {
      var wn = 2 * Math.PI * k * f0 / sr, cr = Math.cos(wn), ci = Math.sin(wn), pr = 1, pi_ = 0, sr_ = 0, si = 0;
      for (i = 0; i < L; i++) { var v = x[i] * w[i]; sr_ += v * pr; si -= v * pi_; var nr = pr * cr - pi_ * ci; pi_ = pr * ci + pi_ * cr; pr = nr; if ((i & 1023) === 1023) { var m = Math.hypot(pr, pi_); pr /= m; pi_ /= m; } }
      re[k] = 2 * sr_ / wsum; im[k] = 2 * si / wsum;
    }
    /* noise reference: the same measurement half-way between harmonics */
    var nz = new Float64Array(nmax + 1);
    for (k = 1; k <= nmax; k++) {
      var wn2 = 2 * Math.PI * (k + 0.5) * f0 / sr, cr2 = Math.cos(wn2), ci2 = Math.sin(wn2), pr2 = 1, pi2 = 0, a2 = 0, b2 = 0;
      for (i = 0; i < L; i++) { var v2 = x[i] * w[i]; a2 += v2 * pr2; b2 -= v2 * pi2; var n2 = pr2 * cr2 - pi2 * ci2; pi2 = pr2 * ci2 + pi2 * cr2; pr2 = n2; if ((i & 1023) === 1023) { var m2 = Math.hypot(pr2, pi2); pr2 /= m2; pi2 /= m2; } }
      nz[k] = 2 * Math.hypot(a2, b2) / wsum;
    }
    return { re: re, im: im, noise: nz };
  }

  /* The recording chain, measured on a saw.  A rising ramp 2 ph - 1 = -(2/pi) sum sin(2 pi k ph) / k, so in the (re, im) convention of harmonics() (a cosine series, a e^{j phi})
   * the ideal coefficient of harmonic k is (0, 2/(pi k)) when ph starts at 0.  The response H_k = X_k / S_k still holds the start time of the note as a phase that grows
   * linearly with k: that slope is fitted and taken out (the strongest harmonics decide), a constant phase offset stays in, as it is part of the chain. */
  function chainFromSaw(sawH, nmax) {
    var hre = new Float64Array(nmax + 1), him = new Float64Array(nmax + 1), wgt = new Float64Array(nmax + 1), un = new Float64Array(nmax + 1), k, prev = 0, cum = 0;
    for (k = 1; k <= nmax; k++) {
      var sk = 2 / (Math.PI * k);   /* S_k = (0, sk): X / S = (im / sk, -re / sk) */
      hre[k] = sawH.im[k] / sk; him[k] = -sawH.re[k] / sk;
      var snr = sawH.noise[k] > 0 ? Math.hypot(sawH.re[k], sawH.im[k]) / sawH.noise[k] : 1e9;
      wgt[k] = snr > 4 ? Math.pow(Math.hypot(hre[k], him[k]), 2) : 0;
      var ph = Math.atan2(him[k], hre[k]);
      if (k > 1) { var d = ph - prev; while (d > Math.PI) d -= 2 * Math.PI; while (d < -Math.PI) d += 2 * Math.PI; cum += d; } else cum = ph;
      prev = ph; un[k] = cum;
    }
    var sw = 0, sk1 = 0, su = 0, skk = 0, sku = 0;
    for (k = 1; k <= Math.min(nmax, 60); k++) { var w = wgt[k]; sw += w; sk1 += w * k; su += w * un[k]; skk += w * k * k; sku += w * k * un[k]; }
    var det = sw * skk - sk1 * sk1, slope = det > 0 ? (sw * sku - sk1 * su) / det : 0;
    var outRe = new Float64Array(nmax + 1), outIm = new Float64Array(nmax + 1);
    for (k = 1; k <= nmax; k++) {
      var m = Math.hypot(hre[k], him[k]);
      if (wgt[k] === 0 && k > 1) { /* no usable saw harmonic here: carry the last good response */ outRe[k] = outRe[k - 1]; outIm[k] = outIm[k - 1]; continue; }
      var p2 = un[k] - slope * k; outRe[k] = m * Math.cos(p2); outIm[k] = m * Math.sin(p2);
    }
    return { re: outRe, im: outIm };
  }

  /* The chain response at harmonic j of a fundamental that is half the note frequency: even j sit on a measured saw harmonic, odd j in between (smooth: interpolated). */
  function chainAtHalf(chain, j, nk) {
    if (j % 2 === 0) { var k = Math.min(j / 2, nk); return [chain.re[k], chain.im[k]]; }
    var k0 = Math.max(1, (j - 1) / 2), k1 = Math.min(nk, (j + 1) / 2);
    var m0 = Math.hypot(chain.re[k0], chain.im[k0]), m1 = Math.hypot(chain.re[k1], chain.im[k1]), p0 = Math.atan2(chain.im[k0], chain.re[k0]), p1 = Math.atan2(chain.im[k1], chain.re[k1]);
    var dp = p1 - p0; while (dp > Math.PI) dp -= 2 * Math.PI; while (dp < -Math.PI) dp += 2 * Math.PI;
    var m = Math.sqrt(m0 * m1), p = p0 + dp / 2; return [m * Math.cos(p), m * Math.sin(p)];
  }

  /* Does the wave repeat every two cycles?  True when more than a few per cent of its energy sits at odd multiples of half the note frequency. */
  function detectTwo(x, sr, f0) {
    var H = harmonics(x, sr, f0 / 2, 200), odd = 0, all = 0;
    for (var j = 1; j <= 200; j++) { if (j * f0 / 2 > 0.45 * sr) break; var e = H.re[j] * H.re[j] + H.im[j] * H.im[j]; all += e; if (j % 2) odd += e; }
    return all > 0 && odd / all > 0.04;
  }

  /* wave harmonics + chain response -> the record payload (PAYLOAD bytes) and a short report.
   * opts.two: waveH was measured on half the note frequency (harmonic j = j * f0 / 2) and the stored table spans two cycles. */
  function makePayload(waveH, chain, f0, sr, opts) {
    opts = opts || {}; var snrMin = opts.snrDb == null ? 8 : opts.snrDb, k, two = !!opts.two;
    var nk = Math.min(MAXH, Math.floor(0.45 * sr / f0)), nmax = two ? Math.min(MAXH, Math.floor(0.45 * sr / (f0 / 2))) : nk;
    var cre = new Float64Array(nmax + 1), cim = new Float64Array(nmax + 1), amp = new Float64Array(nmax + 1);
    for (k = 1; k <= nmax; k++) {
      var c = two ? chainAtHalf(chain, k, nk) : [chain.re[k], chain.im[k]];
      var d = c[0] * c[0] + c[1] * c[1];
      if (d < 1e-12) continue;
      var snr = waveH.noise[k] > 0 ? Math.hypot(waveH.re[k], waveH.im[k]) / waveH.noise[k] : 1e9;
      if (snr < Math.pow(10, snrMin / 20)) continue;
      cre[k] = (waveH.re[k] * c[0] + waveH.im[k] * c[1]) / d; cim[k] = (waveH.im[k] * c[0] - waveH.re[k] * c[1]) / d; amp[k] = Math.hypot(cre[k], cim[k]);
    }
    var ks = 1, pk = 0, rms2 = 0; for (k = 1; k <= nmax; k++) { if (amp[k] > pk) { pk = amp[k]; ks = k; } rms2 += amp[k] * amp[k] / 2; }
    var out = new Uint8Array(PAYLOAD), top = 0;
    if (pk <= 0) return { payload: out, rmsDb: 0, harmonics: 0, ok: false, two: two };
    var ref = Math.atan2(cim[ks], cre[ks]) / ks;   /* time shift so the strongest harmonic has phase 0: a cyclic shift of the wave, which does not change the sound */
    for (k = 1; k <= nmax; k++) {
      if (amp[k] <= 0) continue;
      var code = Math.round(255 + 20 * Math.log10(amp[k] / pk) / 0.4); if (code < 1) continue;
      var ph = Math.atan2(cim[k], cre[k]) - k * ref; ph = ((ph % (2 * Math.PI)) + 2 * Math.PI) % (2 * Math.PI);
      out[1 + k] = Math.min(255, code); out[1 + MAXH + k] = Math.round(ph / (2 * Math.PI) * 256) & 255; top = k;
    }
    /* phase convention of the firmware: sin(2 pi k i / 256 + phase); a cosine-series phase theta equals a sine-series phase theta + pi/2 */
    for (k = 1; k <= top; k++) if (out[1 + k]) out[1 + MAXH + k] = (out[1 + MAXH + k] + 64) & 255;
    var sawRms = Math.sqrt(0.5 * (function () { var s = 0; for (var j = 1; j <= nk; j++) s += Math.pow(2 / (Math.PI * j), 2); return s; })());
    var rmsDb = 20 * Math.log10(Math.sqrt(rms2) / sawRms);
    out[0] = (Math.max(-128, Math.min(127, Math.round(rmsDb * 4)))) & 255; out[1] = top; out[PAYLOAD - 1] = two ? 1 : 0;
    return { payload: out, rmsDb: rmsDb, harmonics: top, ok: top > 0, two: two };
  }

  /* Whole measurement of one recorded wave: pitch, harmonics (of half the pitch when the wave spans two cycles), calibration, payload. */
  function measureWave(x, sr, fNom, chain) {
    var f = estimateF0(x, sr, fNom), two = detectTwo(x, sr, f), H = harmonics(x, sr, two ? f / 2 : f, MAXH);
    return makePayload(H, chain, f, sr, { two: two });
  }

  function pack7(bytes) { var o = [], i, j; for (i = 0; i < bytes.length; i += 7) { var m = 0, k = Math.min(7, bytes.length - i); for (j = 0; j < k; j++) if (bytes[i + j] & 0x80) m |= 1 << j; o.push(m); for (j = 0; j < k; j++) o.push(bytes[i + j] & 0x7F); } return o; }
  function putMessage(n, payload) { return [0xF0, 0x7D, 0x4D, 0x53, 0x31, 0x20, n].concat(pack7(payload), [0xF7]); }
  function checksum(payload) { var s = 0; for (var i = 0; i < payload.length; i++) s += payload[i] * (i + 1); return (s & 0x1FFFFF) | 0x200000; }

  var api = { MAXH: MAXH, PAYLOAD: PAYLOAD, estimateF0: estimateF0, harmonics: harmonics, chainFromSaw: chainFromSaw, makePayload: makePayload, measureWave: measureWave, detectTwo: detectTwo, pack7: pack7, putMessage: putMessage, checksum: checksum, fftInPlace: fftInPlace };
  if (typeof module !== 'undefined' && module.exports) module.exports = api; else root.WaveCap = api;
})(typeof self !== 'undefined' ? self : this);
