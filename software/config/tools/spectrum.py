#!/usr/bin/env python3
"""Draws which pitches are in a sound, from left to right as time goes by: spectrum.py SOUND.wav RESULT.jpg

Low pitches are at the bottom, and every octave is equally high. The brighter, the louder.
"""
import sys
import wave

import cv2
import numpy as np

WIDTH, HEIGHT = 784, 330  # pixels, as large as a picture can be on BB's display
BOTTOM, TOP = 26, 26  # room for the texts
LOWEST = 60.0  # Hz
RANGE = 60.0  # dB from the darkest to the brightest
QUIETEST = -70.0  # dB; the brightest colour is never for less, so that silence stays dark
# From the background of the display over the colour of the face to white, as blue, green and red.
COLORS = np.array([[0x4D, 0x1B, 0x0B], [0xA0, 0x66, 0x2C], [0xFF, 0xD3, 0x8F], [0xFF, 0xFF, 0xFF]], float)
TEXT = (0xFF, 0xF6, 0xF4)
NOTES = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"]


def read(path):
    with wave.open(path, "rb") as file:
        if file.getsampwidth() != 2 or file.getnchannels() != 1:
            sys.exit("the sound is not one channel of 16-bit samples")
        return file.getframerate(), np.frombuffer(file.readframes(file.getnframes()), dtype="<i2") / 32768.0


def loudness(sound, rate, edges, columns):
    """The dB between every two of the edges, in Hz, at evenly spaced times, and the strongest frequency of all."""
    size = 2 ** int(round(np.log2(rate * 0.064)))  # about 64 ms: short enough for words, long enough for a low voice
    window = np.hanning(size)
    sound = np.concatenate([np.zeros(size // 2), sound, np.zeros(size)])
    starts = np.linspace(0, len(sound) - size - size // 2, columns).astype(int)
    step = rate / (4.0 * size)  # Hz between two frequencies; the zeros that rfft adds make them finer
    # At least one frequency in each row, and none of them in no row, so that a clear high tone is not lost.
    first = np.round(edges / step).astype(int)
    picture, total = np.empty((len(edges) - 1, columns)), 0
    for column, start in enumerate(starts):  # one by one, which needs little memory
        strength = np.abs(np.fft.rfft(sound[start:start + size] * window, 4 * size)) * 2 / window.sum()
        total = total + strength ** 2
        picture[:, column] = np.maximum.reduceat(strength[:first[-1] + 1], first[:-1])
    best = max(1, first[0]) + int(np.argmax(total[max(1, first[0]):first[-1]]))
    before, at, after = np.log(total[best - 1:best + 2] + 1e-20)
    bend = before - 2 * at + after  # the top is between two frequencies, as of a parabola
    best += 0 if bend >= 0 else float(np.clip((before - after) / 2 / bend, -0.5, 0.5))
    return 20 * np.log10(np.maximum(picture, 1e-7)), best * step


def text_width(text):
    return cv2.getTextSize(text, cv2.FONT_HERSHEY_SIMPLEX, 0.5, 1)[0][0]


def label(image, text, x, y, right=False):
    if right:
        x -= text_width(text)
    cv2.putText(image, text, (int(x), int(y)), cv2.FONT_HERSHEY_SIMPLEX, 0.5, TEXT, 1, cv2.LINE_AA)


def main():
    if len(sys.argv) != 3:
        sys.exit("usage: spectrum.py SOUND.wav RESULT.jpg")
    rate, sound = read(sys.argv[1])
    if len(sound) < rate // 10:
        sys.exit("less than 0.1 s of sound")
    seconds = len(sound) / float(rate)
    highest = min(8000.0, rate / 2.0)
    marks = {f: "%d Hz" % f if f < 1000 else "%d kHz" % (f // 1000) for f in [100, 200, 500, 1000, 2000, 5000]}
    left = max(text_width(text) for text in marks.values()) + 14  # the letters differ between versions of OpenCV
    width, height = WIDTH - left, HEIGHT - TOP - BOTTOM
    octaves = np.log2(highest / LOWEST)
    edges = LOWEST * 2 ** (np.linspace(0, 1, height + 1) * octaves)
    picture, pitch = loudness(sound, rate, edges, width)
    picture = picture[::-1]  # the low ones at the bottom
    top = max(float(picture.max()), QUIETEST)
    shade = np.clip((picture - top + RANGE) / RANGE, 0, 1) * (len(COLORS) - 1)
    image = np.empty((HEIGHT, WIDTH, 3), np.uint8)
    image[:] = COLORS[0]
    for channel in range(3):
        image[TOP:TOP + height, left:, channel] = np.interp(shade, range(len(COLORS)), COLORS[:, channel])

    for frequency, text in sorted(marks.items()):
        if frequency < highest:
            y = TOP + np.log2(highest / frequency) / octaves * (height - 1)
            cv2.line(image, (left - 6, int(y)), (left - 1, int(y)), TEXT, 1)
            label(image, text, left - 10, y + 5, True)
    every = next(s for s in [0.1, 0.5, 1, 2, 5, 10, 60, 600] if seconds / s <= 10)
    for i in range(int(seconds / every) + 1):
        x = WIDTH - 1 - i * every / seconds * (width - 1)
        cv2.line(image, (int(x), TOP + height), (int(x), TOP + height + 5), TEXT, 1)
        text = "%g s" % (-i * every) if i else "end"
        if x - left > 20:
            label(image, text, min(x + 16, WIDTH - 2), HEIGHT - 5, True)

    if float(picture.max()) <= QUIETEST:
        print("no sound in %.1f s" % seconds)
    else:
        note = int(round(12 * np.log2(pitch / 440.0))) + 69
        print("strongest: %d Hz, about %s%d" % (round(pitch), NOTES[note % 12], note // 12 - 1))
    if not cv2.imwrite(sys.argv[2], image, [cv2.IMWRITE_JPEG_QUALITY, 92]):
        sys.exit("cannot write the picture")


if __name__ == "__main__":
    main()
