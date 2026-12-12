
import cv2
from laptop.ocr.ocr import recognize_text

camera = cv2.VideoCapture(1, cv2.CAP_DSHOW)

camera.set(cv2.CAP_PROP_FRAME_WIDTH, 1920)
camera.set(cv2.CAP_PROP_FRAME_HEIGHT, 1080)

if not camera.isOpened():
    print("Camera not detected!")
    exit()

print("Press C to capture and recognize text")
print("Press Q to quit")

while True:
    success, frame = camera.read()

    if not success:
        print("Failed to capture image")
        break

    cv2.imshow("Webcam OCR Test", frame)

    key = cv2.waitKey(1) & 0xFF

    if key == ord('c'):
        cv2.imwrite("webcam_capture.png", frame)

        status, text = recognize_text(frame)

        print("-----------------------------")
        print("OCR status:", status)
        print("Recognized text:", text)
        print("-----------------------------")

    elif key == ord('q'):
        break

camera.release()
cv2.destroyAllWindows()
