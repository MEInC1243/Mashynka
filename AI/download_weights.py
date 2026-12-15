"""Завантажує ваги Video Depth Anything Small (vits) у папку checkpoints/."""
import sys
from pathlib import Path

import requests

URL = (
    "https://huggingface.co/depth-anything/Video-Depth-Anything-Small/"
    "resolve/main/video_depth_anything_vits.pth"
)
# Той самий шлях, що й CHECKPOINT в основному скрипті
DEST = Path("checkpoints/video_depth_anything_vits.pth")


def download():
    if DEST.exists():
        print(f"Файл уже є: {DEST.resolve()}")
        return

    DEST.parent.mkdir(parents=True, exist_ok=True)
    # Спершу качаємо в тимчасовий файл, щоб не лишити "битих" ваг
    part = DEST.with_name(DEST.name + ".part")

    with requests.get(URL, stream=True, timeout=(10, 60)) as response:
        response.raise_for_status()
        total = int(response.headers.get("content-length", 0))
        done = 0

        with open(part, "wb") as f:
            for chunk in response.iter_content(chunk_size=1024 * 1024):
                f.write(chunk)
                done += len(chunk)
                percent = f" ({done * 100 / total:.1f}%)" if total else ""
                print(f"\rЗавантажено: {done / 1e6:.1f} МБ{percent}", end="")

    if total and done != total:
        raise IOError(f"Файл неповний: {done} з {total} байт")

    part.replace(DEST)
    print(f"\nГотово: {DEST.resolve()}")


if __name__ == "__main__":
    try:
        download()
    except (requests.RequestException, OSError) as e:
        print(f"\nПомилка завантаження: {e}")
        sys.exit(1)
