"""Export the pinned Immortal TorchScript actor using only Python and NumPy."""

import argparse
from collections import OrderedDict
from dataclasses import dataclass
import hashlib
import io
from pathlib import Path
import pickle
import re
import struct
import zipfile

import numpy as np


ROOT = Path(__file__).resolve().parents[1]
UPSTREAM = ROOT.parent / "build" / "immortal-upstream"
WEIGHTS = ROOT / "assets" / "bots" / "immortal-v1.bin"
SOURCE_SHA256 = "8f1429b2a552ced897867051686ef69023c173f2f68d341c4e76bd8b35ce673a"
MAGIC = b"BTNBOT01"
DIMS = (107, 512, 512, 512, 512, 512, 512, 126)
HEADER = struct.Struct("<8s4I")
LAYER = struct.Struct("<2I")
SLOPE = np.float32(0.01)


@dataclass(frozen=True)
class Storage:
    key: str
    length: int


def module_type(module, name):
    return type(name, (), {"torch_type": f"{module}.{name}"})


MODULES = {
    (f"__torch__.{module}", name): module_type(f"__torch__.{module}", name)
    for module, name in (
        ("rocket_learn.agent.discrete_policy", "DiscretePolicy"),
        ("torch.nn.modules.container", "Sequential"),
        ("torch.nn.modules.linear", "Linear"),
        ("torch.nn.modules.linear.___torch_mangle_0", "Linear"),
        ("torch.nn.modules.linear.___torch_mangle_1", "Linear"),
        ("torch.nn.modules.activation", "LeakyReLU"),
        ("rocket_learn.utils.util", "SplitLayer"),
    )
}
FLOAT_STORAGE = object()


class ActorUnpickler(pickle.Unpickler):
    """Interpret serialized module metadata and CPU FloatStorage views."""

    def __init__(self, archive):
        super().__init__(io.BytesIO(archive.read("jit/data.pkl")))
        self.archive = archive

    def find_class(self, module, name):
        key = (module, name)
        if key in MODULES:
            return MODULES[key]
        if key == ("torch", "FloatStorage"):
            return FLOAT_STORAGE
        if key == ("torch._utils", "_rebuild_tensor_v2"):
            return self.tensor
        if key == ("collections", "OrderedDict"):
            return OrderedDict
        raise pickle.UnpicklingError(f"Unexpected global {module}.{name}")

    def persistent_load(self, pid):
        kind, dtype, key, device, length = pid
        if (kind != "storage" or dtype is not FLOAT_STORAGE or device != "cpu"
                or not isinstance(key, str) or not key.isdecimal() or length <= 0):
            raise pickle.UnpicklingError(f"Unsupported storage {pid!r}")
        return Storage(key, length)

    def tensor(self, storage, offset, shape, strides, requires_grad, hooks):
        del requires_grad, hooks
        raw = self.archive.read(f"jit/data/{storage.key}")
        if len(raw) != storage.length * 4:
            raise ValueError(f"Wrong FloatStorage size for {storage.key}")
        return np.ndarray(shape, dtype="<f4", buffer=raw, offset=offset * 4,
                          strides=tuple(stride * 4 for stride in strides))


def read_actor(path):
    raw = path.read_bytes()
    if hashlib.sha256(raw).hexdigest() != SOURCE_SHA256:
        raise ValueError(f"Actor does not match the pinned Immortal jit.pt: {path}")
    with zipfile.ZipFile(io.BytesIO(raw)) as archive:
        prefix = "jit/code/__torch__/"
        def code(file):
            return archive.read(prefix + file).decode("utf-8")
        policy = code("rocket_learn/agent/discrete_policy.py")
        sequential = code("torch/nn/modules/container.py")
        activation = code("torch/nn/modules/activation.py")
        split = code("rocket_learn/utils/util.py")
        calls = re.findall(r"(?:input\d+ = |return )\(_(\d+)\).forward\(input\d*, \)", sequential)
        if (calls != [str(index) for index in range(14)]
                or "return (net).forward(obs, )" not in policy
                or "return _0(input, 0.01, False, )" not in activation
                or "return torch.split(x, [_0], -1)" not in split):
            raise ValueError("Unexpected TorchScript forward graph")

        modules = vars(ActorUnpickler(archive).load().net)
        if modules["13"].splits != (126,):
            raise ValueError("Expected one 126-logit action head")

        layers = []
        for index, (inputs, outputs) in enumerate(zip(DIMS, DIMS[1:])):
            module = modules[str(index * 2)]
            file = module.torch_type.removeprefix("__torch__.").rsplit(".", 1)[0]
            if "return torch.linear(input, weight, bias)" not in code(file.replace(".", "/") + ".py"):
                raise ValueError("Expected output-major torch.linear weights")
            if index < len(DIMS) - 2 and not modules[str(index * 2 + 1)].torch_type.endswith(".LeakyReLU"):
                raise ValueError("Expected LeakyReLU between linear layers")
            if module.weight.shape != (outputs, inputs) or module.bias.shape != (outputs,):
                raise ValueError(f"Wrong shape for linear layer {index}")
            layers.append((module.weight, module.bias))
        return layers


def archive_forward(layers, observations):
    result = observations.astype(np.float64)
    for weight, bias in layers[:-1]:
        linear = result @ weight.T + bias
        result = np.where(linear >= 0, linear, linear * SLOPE)
    weight, bias = layers[-1]
    return result @ weight.T + bias


def serialize(layers):
    data = io.BytesIO()
    data.write(HEADER.pack(MAGIC, 1, DIMS[0], DIMS[-1], len(layers)))
    for weight, bias in layers:
        outputs, inputs = weight.shape
        data.write(LAYER.pack(inputs, outputs))
        data.write(weight.tobytes(order="C"))
        data.write(bias.tobytes(order="C"))
    return data.getvalue()


def binary_forward(data, observations):
    stream = io.BytesIO(data)
    if HEADER.unpack(stream.read(HEADER.size)) != (MAGIC, 1, DIMS[0], DIMS[-1], len(DIMS) - 1):
        raise ValueError("Invalid binary header")
    result = observations.astype(np.float64)
    for index, (inputs, outputs) in enumerate(zip(DIMS, DIMS[1:])):
        if LAYER.unpack(stream.read(LAYER.size)) != (inputs, outputs):
            raise ValueError(f"Wrong dimensions for binary layer {index}")
        weight = np.frombuffer(stream.read(4 * inputs * outputs), dtype="<f4").reshape(outputs, inputs)
        bias = np.frombuffer(stream.read(4 * outputs), dtype="<f4")
        result = np.einsum("bi,oi->bo", result, weight) + bias
        if outputs != DIMS[-1]:
            result = np.maximum(result, 0) + SLOPE * np.minimum(result, 0)
    if stream.read(1):
        raise ValueError("Unexpected bytes after the last layer")
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, default=UPSTREAM / "jit.pt")
    parser.add_argument("--output", type=Path, default=WEIGHTS)
    args = parser.parse_args()

    # These fixtures execute the original observation builder, with no RLBot or Torch import.
    from verify_neural_bot import reference_cases

    layers = read_actor(args.source)
    data = serialize(layers)
    realistic, cases, _ = reference_cases(args.source.parent)
    rng = np.random.default_rng(50479)
    observations = np.concatenate((rng.normal(0, 1, (64, DIMS[0])).astype(np.float32),
                                   realistic))
    expected = archive_forward(layers, observations)
    actual = binary_forward(data, observations)
    np.testing.assert_allclose(actual, expected, rtol=0, atol=1e-4)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_bytes(data)
    np.testing.assert_array_equal(binary_forward(args.output.read_bytes(), observations), actual)
    print(f"{args.output}: {len(data):,} bytes, SHA-256 {hashlib.sha256(data).hexdigest()}")
    print(f"{len(observations)} observations ({len(cases)} structured game states), "
          f"max round-trip logit error {np.max(np.abs(actual - expected)):.3g}")


if __name__ == "__main__":
    main()
