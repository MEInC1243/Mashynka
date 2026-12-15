import cv2
import requests
import threading
import time
import numpy as np
import torch

from pathlib import Path
from video_depth_anything.video_depth_stream import VideoDepthAnything

STREAM_URL = "http://192.168.4.1/stream"

latest_frame = None
frame_lock = threading.Lock()
is_running = True

# ---------- НАЛАШТУВАННЯ ----------
INPUT_SIZE = 518
CHECKPOINT = Path("checkpoints/video_depth_anything_vits.pth")
FRAMES_WALL = 3

# Поріг близької області на нормалізованій карті глибини
NEAR_THRESHOLD = 0.8
NEAR_IS_HIGHER = True

ALARM_PERCENT = 40.0
FRAMES_BEFORE_WALL = 3
WALL_PERCENT = 15
# ----------------------------------
import socket

ESP_IP = "192.168.4.1"
CONTROL_PORT = 81


def send_control_cmd(cmd: str):
    """Прямая и мгновенная отправка HTTP-запроса через TCP socket."""

    def _send():
        try:
            # Создаем обычный TCP сокет
            s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
            s.settimeout(1.0)  # Таймаут 1 секунда
            s.connect((ESP_IP, CONTROL_PORT))

            # Формируем минимальный HTTP-запрос
            request = f"GET /{cmd} HTTP/1.1\r\nHost: {ESP_IP}\r\nConnection: close\r\n\r\n"
            s.sendall(request.encode('utf-8'))

            # Считываем ответ и закрываем
            s.recv(128)
            s.close()
            print(f" [Успешно отправлено на ESP: /{cmd}]")
        except Exception as e:
            print(f"\n [Ошибка отправки /{cmd}]: {e}")

    threading.Thread(target=_send, daemon=True).start()

def receive_stream():
    global latest_frame, is_running

    while is_running:
        try:
            with requests.get(STREAM_URL, stream=True, timeout=(3, 5)) as response:
                response.raise_for_status()
                stream = response.raw

                while is_running:
                    line = stream.readline()
                    if not line:
                        break

                    if not line.strip().startswith(b"--frame"):
                        continue

                    content_length = None
                    while True:
                        line = stream.readline()
                        if not line or line in (b"\r\n", b"\n"):
                            break
                        if line.lower().startswith(b"content-length:"):
                            content_length = int(line.split(b":", 1)[1].strip())

                    if not content_length:
                        break

                    jpeg = stream.read(content_length)
                    if len(jpeg) != content_length:
                        break

                    stream.read(2)

                    frame = cv2.imdecode(
                        np.frombuffer(jpeg, dtype="uint8"),
                        cv2.IMREAD_COLOR
                    )

                    if frame is not None:
                        with frame_lock:
                            latest_frame = frame

        except Exception as e:
            print("Стрим перервано:", e)
            time.sleep(0.5)


def analyze_depth(depth):
    low, high = np.percentile(depth, [2, 98])

    if high > low:
        normalized = np.clip((depth - low) / (high - low), 0.0, 1.0)
    else:
        normalized = np.zeros_like(depth, dtype=np.float32)

    if NEAR_IS_HIGHER:
        near_mask = normalized >= NEAR_THRESHOLD
    else:
        near_mask = normalized <= NEAR_THRESHOLD

    near_percent = np.mean(near_mask) * 100.0

    print(f"\rБлизька область: {near_percent:.1f}%", end="")
    return near_percent


def main():
    global is_running
    is_running = True

    if not CHECKPOINT.exists():
        raise FileNotFoundError(f"Не знайдено ваги моделі: {CHECKPOINT.resolve()}")

    device = "cuda" if torch.cuda.is_available() else "cpu"
    fp32 = device == "cpu"

    print("Пристрій:", device)

    model = VideoDepthAnything(
        encoder="vits",
        features=64,
        out_channels=[48, 96, 192, 384]
    )

    state = torch.load(str(CHECKPOINT), map_location="cpu")
    model.load_state_dict(state, strict=True)
    model = model.to(device).eval()

    print("Натисни Q або ESC для виходу.")

    frame_number = 0
    thread = threading.Thread(target=receive_stream, daemon=True)
    thread.start()

    try:
        was_rotate = True
        near_frames = 0
        wall_frames = 0

        while True:
            with frame_lock:
                frame = latest_frame.copy() if latest_frame is not None else None

            if frame is None:
                cv2.waitKey(1)
                time.sleep(0.01)
                continue

            rgb = cv2.cvtColor(frame, cv2.COLOR_BGR2RGB)

            with torch.inference_mode():
                depth = model.infer_video_depth_one(
                    rgb,
                    input_size=INPUT_SIZE,
                    device=device,
                    fp32=fp32
                )

                near_percent = analyze_depth(depth)

                if near_percent >= ALARM_PERCENT:
                    near_frames += 1
                else:
                    near_frames = 0

                if near_percent <= WALL_PERCENT:
                    wall_frames += 1
                else:
                    wall_frames = 0

                # Условие: Поворот
                if near_frames >= FRAMES_BEFORE_WALL and was_rotate:
                    print("\n[CMD SENT] Повертай")
                    send_control_cmd("rotate")
                    near_frames = 0
                    was_rotate = False
                    wall_frames = 0

                # Условие: Можно двигаться
                if wall_frames >= FRAMES_WALL and not was_rotate:
                    print("\n[CMD SENT] Можна рухатись")
                    send_control_cmd("move")
                    wall_frames = 0
                    was_rotate = True
                    near_frames = 0

            # Визуализация
            low, high = np.percentile(depth, [2, 98])
            normalized = np.clip((depth - low) / (high - low), 0.0, 1.0) if high > low else np.zeros_like(depth)
            depth_gray = (normalized * 255).astype(np.uint8)
            depth_color = cv2.applyColorMap(depth_gray, cv2.COLORMAP_TURBO)

            original_view = cv2.resize(frame, (480, 360), interpolation=cv2.INTER_NEAREST)
            depth_view = cv2.resize(depth_color, (480, 360), interpolation=cv2.INTER_NEAREST)

            cv2.putText(original_view, "CAMERA", (10, 25), cv2.FONT_HERSHEY_SIMPLEX, 0.6, (0, 255, 0), 2)
            cv2.putText(depth_view, "RELATIVE DEPTH", (10, 25), cv2.FONT_HERSHEY_SIMPLEX, 0.6, (255, 255, 255), 2)

            combined = cv2.hconcat([original_view, depth_view])
            cv2.imshow("Video Depth Anything", combined)

            frame_number += 1
            key = cv2.waitKey(1) & 0xFF
            if key == ord("q") or key == 27:
                break
    finally:
        is_running = False
        thread.join(timeout=2.0)
        cv2.destroyAllWindows()


if __name__ == "__main__":
    main()