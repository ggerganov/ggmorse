## ggmorse-bench

Measure the character error rate (CER) of the decoder on generated Morse code with white noise

The text is encoded with the GGMorse encoder at each speed, noise is added with a fixed seed, and the result is decoded in-process. The CER is the edit distance between the decoded and the transmitted text, divided by the length of the transmitted text, so it can be above 100% when the decoder outputs extra characters. The SNR is the power of the key-down tone over the power of the noise in a 500 Hz bandwidth.

```
Usage: ./bin/ggmorse-bench [-tTEXT] [-wLIST] [-sLIST] [-nN] [-fN] [-p] [-qN] [-xN]
    -tTEXT - text to transmit (default: a short QSO)
    -wLIST - comma-separated speeds in words-per-minute, each in [5, 55] (default: 12,20,28,36)
    -sLIST - comma-separated SNRs in dB, tone power over noise power in 500 Hz (default: 20,6,3)
    -nN    - number of noise seeds per speed and SNR (default: 3)
    -fN    - frequency of the tone in Hz, N in [200, 1200] (default: 600)
    -p     - give the frequency and the speed to the decoder (default: auto)
    -qN    - squelch ratio of the decoder, 0 to disable (default: 5)
    -xN    - decode N seconds of noise only and count the decoded characters
```

### Examples

- Default speeds and SNRs. The decoded text is printed for each run, followed by the table:

  ```bash
  ./bin/ggmorse-bench

  [+] CER (%), mean over 3 seeds

    WPM  |   +20 dB |    +6 dB |    +3 dB
     12  |      0.0 |      0.0 |      0.0
     20  |      0.0 |      0.0 |      1.1
     28  |      0.0 |      0.2 |      1.6
     36  |      0.0 |      0.0 |      1.3
   mean  |      0.0 |      0.1 |      1.0
  ```

- Own text, speeds and SNRs. Put the text in quotes. Characters that the encoder does not know are skipped when encoding, so they count as errors:

  ```bash
  ./bin/ggmorse-bench "-tCQ TEST" -w15,25 -s10,0 -n5
  ```

- Characters decoded from 60 seconds of noise without a signal:

  ```bash
  ./bin/ggmorse-bench -x60
  ```

The noise comes from `std::normal_distribution`, which is implemented differently in each standard library, so the numbers can differ slightly between platforms.
