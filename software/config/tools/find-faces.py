#!/usr/bin/env python3
"""Finds faces in a photo with OpenCV, and draws a box around each: find-faces.py PHOTO RESULT

Faces that look at the camera are found best. It does not know whose they are.
"""
import os
import sys

import cv2

FILE = "haarcascade_frontalface_default.xml"


def main():
    if len(sys.argv) != 3:
        sys.exit("usage: find-faces.py PHOTO RESULT")
    photo = cv2.imread(sys.argv[1])
    if photo is None:
        sys.exit("cannot read the photo")
    # JetPack keeps the data of OpenCV outside of its Python package.
    folders = ["/usr/share/opencv4/haarcascades/", "/usr/share/OpenCV/haarcascades/"]
    if hasattr(cv2, "data"):
        folders.insert(0, cv2.data.haarcascades)
    path = next((f + FILE for f in folders if os.path.exists(f + FILE)), None)
    if path is None:
        sys.exit("OpenCV has no " + FILE)

    grey = cv2.equalizeHist(cv2.cvtColor(photo, cv2.COLOR_BGR2GRAY))
    height, width = grey.shape
    least = max(24, min(width, height) // 12)
    faces = cv2.CascadeClassifier(path).detectMultiScale(grey, 1.1, 6, minSize=(least, least))
    print("faces: %d" % len(faces))
    for x, y, w, h in sorted(tuple(int(n) for n in face) for face in faces):
        middle = (x + w / 2) / width
        side = "left" if middle < 1 / 3 else "right" if middle > 2 / 3 else "middle"
        print("face: %s, %d %% of the width" % (side, round(100 * w / width)))
        cv2.rectangle(photo, (x, y), (x + w, y + h), (255, 200, 120), max(2, width // 200))
    if not cv2.imwrite(sys.argv[2], photo):
        sys.exit("cannot write the result")


if __name__ == "__main__":
    main()
