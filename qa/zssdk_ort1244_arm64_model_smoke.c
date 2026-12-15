/* ZSSDK internal QA: real PP-OCRv6 model inference against self-built ORT.
 * Public model files + pinned public ONNX Runtime C API only; no ZSSDK code.
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "onnxruntime_c_api.h"

static const OrtApi* api;

static void fail_status(const char* step, OrtStatus* status) {
  fprintf(stderr, "FAIL %s: %s\n", step, api->GetErrorMessage(status));
  api->ReleaseStatus(status);
  exit(2);
}

#define CHECK(expr) do { OrtStatus* s = (expr); if (s) fail_status(#expr, s); } while (0)

static void require(int condition, const char* detail) {
  if (!condition) { fprintf(stderr, "FAIL: %s\n", detail); exit(3); }
}

int main(int argc, char** argv) {
  require(argc == 3, "usage: ort_model_smoke <det.onnx|rec.onnx> <det|rec>");
  const int rec = !strcmp(argv[2], "rec");
  require(rec || !strcmp(argv[2], "det"), "mode must be det or rec");
  const OrtApiBase* base = OrtGetApiBase();
  require(base != NULL, "missing OrtGetApiBase");
  api = base->GetApi(ORT_API_VERSION);
  require(api != NULL, "unsupported ORT C API version");
  OrtEnv* env = NULL;
  OrtSessionOptions* options = NULL;
  OrtSession* session = NULL;
  OrtAllocator* allocator = NULL;
  CHECK(api->CreateEnv(ORT_LOGGING_LEVEL_WARNING, "zssdk-ort-glibc217", &env));
  CHECK(api->CreateSessionOptions(&options));
  CHECK(api->SetIntraOpNumThreads(options, 2));
  CHECK(api->SetInterOpNumThreads(options, 1));
  CHECK(api->CreateSession(env, argv[1], options, &session));
  CHECK(api->GetAllocatorWithDefaultOptions(&allocator));

  size_t ninputs = 0, noutputs = 0;
  CHECK(api->SessionGetInputCount(session, &ninputs));
  CHECK(api->SessionGetOutputCount(session, &noutputs));
  require(ninputs == 1 && noutputs > 0 && noutputs <= 8,
          "unexpected model input/output counts");

  char* input_name = NULL;
  CHECK(api->SessionGetInputName(session, 0, allocator, &input_name));
  require(input_name != NULL, "missing input name");
  OrtTypeInfo* input_type = NULL;
  CHECK(api->SessionGetInputTypeInfo(session, 0, &input_type));
  const OrtTensorTypeAndShapeInfo* tensor_info = NULL;
  CHECK(api->CastTypeInfoToTensorInfo(input_type, &tensor_info));
  require(tensor_info != NULL, "input is not tensor");
  ONNXTensorElementDataType elem_type;
  CHECK(api->GetTensorElementType(tensor_info, &elem_type));
  require(elem_type == ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT,
          "expected FLOAT32 image input");
  size_t ndim = 0;
  CHECK(api->GetDimensionsCount(tensor_info, &ndim));
  require(ndim == 4, "expected NCHW four-dimensional input");
  int64_t shape[4];
  CHECK(api->GetDimensions(tensor_info, shape, 4));
  const int64_t desired[4] = {1, 3, rec ? 48 : 640, rec ? 320 : 640};
  for (size_t i = 0; i < 4; ++i) {
    if (shape[i] < 1) shape[i] = desired[i];
  }
  require(shape[0] == 1 && shape[1] == 3 && shape[2] >= 1 &&
              shape[3] >= 1 && shape[2] <= 2048 && shape[3] <= 2048,
          "unsupported input dimensions");
  size_t elements = 1;
  for (size_t i = 0; i < 4; ++i) elements *= (size_t)shape[i];
  require(elements <= (size_t)3 * 2048 * 2048, "excessive input tensor");
  float* image = (float*)calloc(elements, sizeof(float));
  require(image != NULL, "image allocation failed");
  for (size_t i = 0; i < elements; ++i) {
    /* Real tensor execution with deterministic synthetic pixel data. */
    image[i] = (float)((i % 251) / 250.0);
  }
  OrtMemoryInfo* memory_info = NULL;
  OrtValue* input_tensor = NULL;
  CHECK(api->CreateCpuMemoryInfo(OrtArenaAllocator, OrtMemTypeDefault,
                                 &memory_info));
  CHECK(api->CreateTensorWithDataAsOrtValue(
      memory_info, image, elements * sizeof(float), shape, ndim,
      ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &input_tensor));

  char* output_names[8] = {0};
  const char* output_ptrs[8] = {0};
  OrtValue* outputs[8] = {0};
  for (size_t i = 0; i < noutputs; ++i) {
    CHECK(api->SessionGetOutputName(session, i, allocator, &output_names[i]));
    output_ptrs[i] = output_names[i];
  }
  const char* input_names[1] = { input_name };
  const OrtValue* input_ptrs[1] = { input_tensor };
  CHECK(api->Run(session, NULL, input_names, input_ptrs, 1,
                 output_ptrs, noutputs, outputs));

  size_t validated = 0;
  for (size_t i = 0; i < noutputs; ++i) {
    require(outputs[i] != NULL, "missing output tensor");
    OrtTensorTypeAndShapeInfo* info = NULL;
    CHECK(api->GetTensorTypeAndShape(outputs[i], &info));
    ONNXTensorElementDataType kind;
    CHECK(api->GetTensorElementType(info, &kind));
    size_t count = 0;
    CHECK(api->GetTensorShapeElementCount(info, &count));
    require(count > 0 && count < 100000000, "empty/huge output tensor");
    if (kind == ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT) {
      float* data = NULL;
      CHECK(api->GetTensorMutableData(outputs[i], (void**)&data));
      for (size_t j = 0; j < count; ++j) {
        require(isfinite(data[j]), "output tensor NaN/Inf");
      }
    } else {
      fprintf(stderr, "FAIL: unexpected output tensor dtype %d\n", (int)kind);
      return 4;
    }
    validated += count;
    printf("OUTPUT[%zu] name=%s type=float elements=%zu PASS\n",
           i, output_names[i], count);
    api->ReleaseTensorTypeAndShapeInfo(info);
    api->ReleaseValue(outputs[i]);
    allocator->Free(allocator, output_names[i]);
  }
  printf("PASS model=%s ort=%s input=%lldx%lldx%lldx%lld output_elements=%zu\n",
         argv[2], base->GetVersionString(),
         (long long)shape[0], (long long)shape[1],
         (long long)shape[2], (long long)shape[3], validated);
  api->ReleaseValue(input_tensor);
  api->ReleaseMemoryInfo(memory_info);
  api->ReleaseTypeInfo(input_type);
  allocator->Free(allocator, input_name);
  api->ReleaseSession(session);
  api->ReleaseSessionOptions(options);
  api->ReleaseEnv(env);
  free(image);
  return 0;
}
