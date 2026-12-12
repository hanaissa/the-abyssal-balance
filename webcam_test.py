
import cv2

camera = cv2.VideoCapture(1, cv2.CAP_DSHOW)

camera.set(cv2.CAP_PROP_FRAME_WIDTH, 1920)
camera.set(cv2.CAP_PROP_FRAME_HEIGHT, 1080)

if not camera.isOpened():
    print("Camera not detected!")
    exit()

print("Press C to capture an image")
print("Press Q to quit")

while True:
    success, frame = camera.read()

    if not success:
        print("Failed to read frame")
        break

    cv2.imshow("USB Webcam", frame)

    key = cv2.waitKey(1) & 0xFF

    if key == ord('c'):
        cv2.imwrite("webcam_capture.png", frame)
        print("Image saved!")

    elif key == ord('q'):
        break

camera.release()
cv2.destroyAllWindows()
