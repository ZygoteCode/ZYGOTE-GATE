# Fast training of small recurrent denoisers: RTX 2060 (Turing, sm_75), Windows 11, PyTorch 2.14.1+cu126

Tags: [V] read on the primary source, [S] search snippet only, [I] my inference or arithmetic. Checked 2026-12-23. Nothing was run or measured.

## A. Runtime-compiled CUDA kernels

- **Release** [V]: absent in 2.7.1, present since [2.8.0](https://github.com/pytorch/pytorch/blob/v2.8.0/torch/cuda/__init__.py), Windows branch included from the start. Private API: pin the version.
- **Signature** [V]: `torch.cuda._compile_kernel(kernel_source, kernel_name, compute_capability=None, cuda_include_dirs=None, nvcc_options=None)` ([source](https://github.com/pytorch/pytorch/blob/v2.14.1/torch/cuda/__init__.py#L1981)). Docstring: "this returns a raw CUDA kernel that operates on raw memory pointers".
- **Call** [V]: `kernel(grid=(x,y,z), block=(x,y,z), args=[...], shared_mem=0, stream=None)`; `grid` counts blocks, `block` counts threads; runs on the current stream ([source](https://github.com/pytorch/pytorch/blob/v2.14.1/torch/cuda/_utils.py#L413)).
- **Arguments** [V, same source]: Python int becomes 32-bit C `int`; Python float becomes C **`double`**, so declare `double` parameters (declaring `float` reads garbage [I]). Tensors must be CUDA or pinned; only the pointer is passed, so check dtype and contiguity yourself [I]. Shared memory of 48 KB or more needs `set_shared_memory_config`.
- **Windows** [V, same source]: loads `nvcuda.dll` and `nvrtc64_120_0.dll`. I could not verify that the cu126 wheel ships the latter: look in `torch\lib`.
- **Main trap** [V]: compilation always asks for the CUDA include folder and raises `OSError` when `CUDA_HOME`, `CUDA_PATH`, `nvcc` and the default toolkit folder are all missing ([source](https://github.com/pytorch/pytorch/blob/v2.14.1/torch/utils/cpp_extension.py#L3307)). With wheels only, set `CUDA_HOME` to any existing folder before importing torch; enough if the kernel includes no headers [I].
- **Autograd**: the kernel is invisible to autograd. PyTorch's test wraps it in `torch.library.custom_op` plus `register_fake` [V] ([test](https://github.com/pytorch/pytorch/blob/v2.14.1/test/test_cuda.py#L11022)), but compiles inside the op: compile once and cache [I]. For training, use `torch.autograd.Function` with a second, reverse-time kernel [I]. `@custom_fwd(device_type='cuda', cast_inputs=torch.float32)` and `@custom_bwd(device_type='cuda')` keep it in fp32 under autocast [V] ([AMP notes](https://github.com/pytorch/pytorch/blob/v2.14.1/docs/source/notes/amp_examples.md)). Check with `gradcheck` [V] ([guide](https://docs.pytorch.org/tutorials/advanced/python_custom_ops.html)) on a `double` build [I].
- **Fallback, CuPy** [V]: `cupy.RawKernel` uses NVRTC and caches binaries on disk ([docs](https://docs.cupy.dev/en/stable/reference/generated/cupy.RawKernel.html)); an official example wraps forward and backward kernels in a PyTorch Function ([docs](https://docs.cupy.dev/en/stable/user_guide/interoperability.html)); Windows wheels exist ([PyPI](https://pypi.org/pypi/cupy-cuda12x/json)). Or vendor `_utils.py`, which is plain ctypes [I].
- **Triton: ruled out.** Torch 2.14.1 requires it only on Linux ([PyPI](https://pypi.org/pypi/torch/2.14.1/json)); upstream has no Windows wheels ([PyPI](https://pypi.org/pypi/triton/json)) and needs compute capability 8.0+ ([README](https://github.com/triton-lang/triton/blob/main/README.md)); `triton-windows` lost Turing after 3.2, while torch 2.14 pairs with 3.8 ([README](https://github.com/triton-lang/triton-windows)) [all V]. Hence no Inductor `torch.compile` on this card [I].

## B. Recurrences that train fast

- **SRU** is our design: matrix products batched over time, then one fused kernel, parallel over batch and hidden size, looping over time. **5-9x faster than cuDNN LSTM** on classification and QA [V] ([paper](https://ar5iv.labs.arxiv.org/html/1709.02755)). Init: highway skip scaled by α = 3, or 1+2·exp(b) with gate bias b [V, same].
- **QRNN**: up to 16x faster [V] ([abstract](https://arxiv.org/abs/1611.01576)).
- **RG-LRU (Griffin)** [V] ([paper](https://arxiv.org/html/2402.19427)): a custom linear-scan kernel was almost 3x faster than the native JAX scan, and the associative scan (S5's method) significantly slower, on TPU-v3. This favours looping inside the kernel.
- **minGRU/minLSTM**: 175x/235x at length 512 on a T4 (also Turing), **but the baselines were plain-PyTorch loops, not cuDNN** [V] ([paper](https://arxiv.org/html/2410.01201v3)).
- Diagonal kernel against cuDNN GRU on Turing: **not found**.
- **Time constants**: RG-LRU draws decay a^c uniformly in [0.9, 0.999], c = 8 [V, Griffin]. Mamba draws Δ log-uniformly in [0.001, 0.1] through an inverse-softplus bias [V] ([code](https://github.com/state-spaces/mamba/blob/main/mamba_ssm/modules/mamba_simple.py)); e^-Δ spans 0.905-0.999, the same range [I]. With a 5.33 ms hop, 0.9 is 51 ms and 0.999 is 5.3 s; gating also needs fast units, so extend down to 0.5 (7.7 ms) [I].
- **Regularisation**: LRU uses a smaller learning rate and no weight decay on recurrent parameters [V] ([paper](https://ar5iv.labs.arxiv.org/html/2303.06349)).
- **Precision: fp32 in the recurrence.** SRU's master branch defaults to fp32 under autocast [V] ([code](https://github.com/asappresearch/sru/blob/master/sru/modules.py#L95)), although its 3.0.0-dev branch defaults to fp16. Mamba advises fp32 parameters because SSMs are sensitive to recurrent dynamics [V] ([README](https://github.com/state-spaces/mamba/blob/main/README.md#precision)). Near 1, fp16 steps are 2^-11, so 1-a at a = 0.999 can be off by up to 24 % [I].

## C. Optimizers and schedules

- **`torch.optim.Muon`** exists since 2.9.0 [V] ([notes](https://github.com/pytorch/pytorch/releases/tag/v2.9.0)). Defaults: lr 1e-3, weight_decay 0.1, momentum 0.95, nesterov True, ns_steps 5, adjust_lr_fn None; 2D parameters only [V] ([source](https://github.com/pytorch/pytorch/blob/v2.14.1/torch/optim/_muon.py)).
- **Poor fit for Turing**: its Newton-Schulz step casts to bf16 [V, same], which PyTorch treats as emulated below capability 8.0 [V] ([source](https://github.com/pytorch/pytorch/blob/v2.14.1/torch/cuda/__init__.py#L231)). It also handles matrices one by one [V]. Write ~30 lines in fp32 with `baddbmm` over stacked equal shapes [I].
- **Split** [V]: hidden matrices to Muon; input and output layers, biases, gains and vectors to AdamW ([post](https://kellerjordan.github.io/posts/muon/)). README start: Muon lr 0.02, wd 0.01; AdamW lr 3e-4, betas (0.9, 0.95), wd 0.01 ([repo](https://github.com/KellerJordan/Muon)).
- **For, on a small network**: airbench (1.97M weights) went from 3.29 to 2.59 A100-seconds [V] ([repo](https://github.com/KellerJordan/cifar10-airbench)), with Muon lr 0.24, momentum 0.6, weights renormalised every step [V] ([code](https://github.com/KellerJordan/cifar10-airbench/blob/master/airbench94_muon.py)).
- **Against**: on 2.7M-33.6M models Muon won all 20 pairs at equal data, but at equal time gained 20-22 % on vision and lost 3-7 % on language; its call took 56-70 % of training time against 6-9 % for AdamW [V] ([abstract](https://arxiv.org/abs/2610.21555)). FLOP overhead is about T·m/B [V, post]: 4 % for m = 256 and 64x500 frames [I]; launches are the real cost [I].
- **Large batches**: Muon keeps data efficiency better than AdamW [V] ([abstract](https://arxiv.org/abs/2505.02222)).
- **SOAP**: lr 3e-3, betas (.95, .95), wd .01, precondition_frequency 10 [V] ([repo](https://github.com/nikhilvyas/SOAP)); over 35 % less wall time than AdamW at large batch [V] ([abstract](https://arxiv.org/abs/2409.11321)).
- **Schedule-Free AdamW** [V] ([README](https://github.com/facebookresearch/schedule_free)): lr 1-10x higher, warm-up advised, needs `optimizer.train()/eval()`, still needs tuning. With a known length, a decaying schedule is simpler [I].
- **Schedules** [V]: airbench ramps from 0.2x to peak at 20 % of training, then to zero ([paper](https://ar5iv.labs.arxiv.org/html/2404.00498)). The NanoGPT record uses tail EMA with a raised learning-rate floor ([README](https://github.com/KellerJordan/modded-nanogpt)).
- **Audio**: RNNoise trains with AdamW, lr 1e-3, betas (0.8, 0.98), batch 128, 2000-frame sequences, lr/(1+5e-5·step) [V] ([script](https://github.com/xiph/rnnoise/blob/main/torch/rnnoise/train_rnnoise.py)). Muon, SOAP or Schedule-Free on speech enhancement: **not found** (two searches).

## D. Speed on Turing and Windows

- **fp16, not bf16**: peak fp16 is twice fp32 (28.5 against 14.2 TFLOPS on the 2080 Ti) [V] ([NVIDIA](https://developer.nvidia.com/blog/nvidia-turing-architecture-in-depth/)).
- **Hidden sync** [V]: `GradScaler.step` calls `.item()` for non-fused optimizers ([source](https://github.com/pytorch/pytorch/blob/v2.14.1/torch/amp/grad_scaler.py#L371)); fused Adam/AdamW avoid it. Custom Muon needs its own inf guard on the GPU [I].
- **Fused AdamW** became faster and more accurate in 2.11 [V] ([notes](https://github.com/pytorch/pytorch/releases/tag/v2.11.0)). EMA: `get_ema_multi_avg_fn` uses `_foreach_lerp_` [V] ([source](https://github.com/pytorch/pytorch/blob/v2.14.1/torch/optim/swa_utils.py#L77)).
- **cuFFT** [V] ([docs](https://docs.nvidia.com/cuda/cufft/index.html)): fp16 works on SM_75 but only for power-of-two sizes and limited range; bf16 needs SM_80; powers of two and batching are fastest. Keep the STFT in fp32 [I].
- **WDDM** [V] ([NVIDIA](https://developer.nvidia.com/blog/leveling-up-cuda-performance-on-wsl2-with-new-enhancements)): without hardware-accelerated GPU scheduling the driver batches launches and serialises submissions; with it, submission works as on Linux. It is a Windows graphics setting [V] ([Microsoft](https://devblogs.microsoft.com/directx/hardware-accelerated-gpu-scheduling/)).
- **CUDA Graphs** [V] ([docs](https://github.com/pytorch/pytorch/blob/v2.14.1/docs/source/notes/cuda.md)): one call replays the captured work, cutting CPU overhead; needs static shapes and no CPU-dependent control flow. Should work without Triton and capture our kernels [I, test it].
- **Time-out** [V]: default 2 s ([Microsoft](https://learn.microsoft.com/en-us/windows-hardware/drivers/display/tdr-registry-keys)); GeForce has no TCC mode ([NVIDIA](https://docs.nvidia.com/cuda/cuda-installation-guide-microsoft-windows/)). Keep kernels under 100 ms [I].
- **Transfers**: `pin_memory().to(non_blocking=True)` on the fly can be twice as slow as plain `.to()` [V] ([tutorial](https://docs.pytorch.org/tutorials/intermediate/pinmem_nonblock.html)); reuse pinned buffers. Side streams need `wait_stream` and `record_stream` [V, CUDA docs]. Better: keep the corpus in VRAM as int16, 346 MB per mono hour at 48 kHz [I].
- Avoid `.item()`, `nonzero`, printing; `channels_last` is for vision convolutions [V] ([guide](https://docs.pytorch.org/tutorials/recipes/recipes/tuning_guide.html)).

## E. Speedrun lessons

[V] from the [airbench paper](https://ar5iv.labs.arxiv.org/html/2404.00498) and [NanoGPT README](https://github.com/KellerJordan/modded-nanogpt); audio transfers are [I].

- Input whitening was the most effective feature (45 to 21 epochs). Audio: frozen per-band normalisation plus decorrelation.
- Identity init: 21 to 18 epochs. NanoGPT zero-initialises projections. Audio: zero-init residual outputs.
- 64x learning rate on norm biases: 18 to 13.5 epochs.
- Less redundancy: alternating flips saved 0-25 %. Audio: never repeat a clean/noise/SNR combination.
- NanoGPT schedules batch size and sequence length. Audio: short, easy segments first.

## Recommended recipe

All [I], built on the evidence above.

1. SRU/RG-LRU-style cell, gates from the input only; one forward and one backward kernel, fp32, layout (T, B, H), one thread per (B, H).
2. Set `CUDA_HOME`, check the NVRTC DLL, compile once, run `gradcheck`; CuPy as fallback.
3. Skip `torch.compile`; try CUDA Graphs with fixed shapes.
4. Time 200 steps in fp32 and in fp16 autocast (dense layers only); keep the faster.
5. Baseline: fused AdamW, lr 1e-3 to 3e-3, betas (0.9, 0.98); lower lr on recurrent parameters; no weight decay on them, biases or gains.
6. Custom batched fp32 Muon on hidden matrices; keep only if it wins at equal wall-clock.
7. Warm up for 10-20 %, then decay linearly to about 5 %; foreach EMA over the last 20-30 %.
8. Decays spread over 0.5-0.999.
9. Frozen input whitening, zero-init output head; try about 10x lr on biases.
10. Corpus in VRAM; random crops, SNR, gain and filtering on the GPU every step.
11. Grow segment length and difficulty; use the largest batch that still improves loss per minute.
12. No syncs (log every 100 steps), kernels under 100 ms, GPU scheduling on. Spend 15 minutes on 2-3 minute A/B runs, the rest on the final runs.
