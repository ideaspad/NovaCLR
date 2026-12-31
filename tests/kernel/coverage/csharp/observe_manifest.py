"""Run the existing differential with the additional authenticated .NET implementation images."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import observe

if __name__ == "__main__":
    observe.FRAMEWORK.update({
        "System.Memory.dll": "5bbec55d9b01c664055180840b651b1b1f01c15f7f45ee84192b95a09f2c355b",
        "System.Threading.dll": "6c2137fb877e647a6c0f8909db8ca7af1e6fe95f19c6e531f6a74539fabcc6ad",
    })
    if "--framework" not in sys.argv:
        sys.argv.append("--framework")
    raise SystemExit(observe.main())
