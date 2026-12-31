"""Mutate private copies of the R0/R1/R3/R6/R7/R8/R9 ABI, catalogs and individual consumers."""
from pathlib import Path
import shutil
import sys
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts"))
import check_docs


class KernelContractDocsTests(unittest.TestCase):
    def test_reject_and_recover(self):
        """Each damaged input alone must fail before the intact copy is accepted again."""
        with tempfile.TemporaryDirectory(prefix="nova-contract-") as tmp:
            root = Path(tmp)
            contract = root / "docs/contracts"
            header = root / "include/novaclr/api.h"
            samples = [root / path.relative_to(ROOT) for path in check_docs.ABI_SAMPLES]
            files = [header, contract / "ABI.md", contract / "error-codes.md", *samples]
            for dst in files:
                dst.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(ROOT / dst.relative_to(root), dst)
            changes = [
                (header, "NCR_ApiR8 base;", "NCR_ApiR7 base;", "NCR_ApiR9"),
                (header, "const NCR_Profile *profile", "NCR_Profile *profile", "NCR_ApiR9"),
                (header, "const NCR_TracingProvider *tracing", "NCR_TracingProvider *tracing", "NCR_ApiR9"),
                (header, "const NCR_Profile *profile,\n                                        const NCR_TracingProvider *tracing",
                 "const NCR_TracingProvider *tracing,\n                                        const NCR_Profile *profile", "NCR_ApiR9"),
                (header, "uint64_t max_worker_steps;", "uint32_t max_worker_steps;", "NCR_Profile"),
                (header, "uint32_t max_resources;\n    uint32_t reserved;",
                 "uint32_t reserved;\n    uint32_t max_resources;", "NCR_Profile"),
                (header, "uint64_t scalar_args[8];", "uint64_t scalar_args[4];", "NCR_TraceEvent"),
                (header, "uint8_t arg_kinds[8];", "uint32_t arg_kinds[8];", "NCR_TraceEvent"),
                (header, "NCR_TraceEnterCallback try_enter_callback;", "void *try_enter_callback;", "NCR_TracingHostGate"),
                (header, "NCR_TraceRegister register_source;", "void *register_source;", "NCR_TracingProvider"),
                (header, "NCR_CALL *NCR_TraceRegister", "*NCR_TraceRegister", "ABI linkage"),
                (header, "NCR_CALL *NCR_TraceUpdateEnable", "*NCR_TraceUpdateEnable", "ABI linkage"),
                (header, "uint64_t callback_lease,\n                                                     uint32_t enabled",
                 "uint32_t enabled,\n                                                     uint64_t callback_lease", "ABI linkage"),
                (header, "NCR_PROFILE_VERSION UINT32_C(1)", "NCR_PROFILE_VERSION UINT32_C(2)", "ABI macro"),
                (header, "NCR_CAP_RUNTIME_LIFETIME UINT32_C(1)", "NCR_CAP_RUNTIME_LIFETIME INT32_C(1)", "ABI macro"),
                (header, "NCR_CAP_PLATFORM_EVENT_TRACING UINT32_C(2)", "NCR_CAP_PLATFORM_EVENT_TRACING UINT32_C(4)", "ABI macro"),
                (header, "NCR_TRACE_OUTCOME_FAILED UINT32_C(2)", "NCR_TRACE_OUTCOME_FAILED UINT32_C(3)", "ABI macro"),
                (contract / "ABI.md", "| seal_profile |", "| seal_other |", "ABI table mismatch"),
                (samples[8], "sizeof(NCR_ApiR9)", "sizeof(NCR_ApiR8)", "ABI negotiation"),
                (samples[8], "->seal_profile(", "->seal(", "ABI mismatch"),
                (header, "NCR_ApiR7 base;", "NCR_ApiR6 base;", "NCR_ApiR8"),
                (header, "uint64_t bits;", "uint32_t bits;", "NCR_Value"),
                (header, "NCR_HostCallback invoke;", "void *invoke;", "NCR_Callback"),
                (header, "const NCR_Callback *callback", "NCR_Callback *callback", "NCR_ApiR8"),
                (header, "NCR_Handle *exception", "NCR_Handle exception", "NCR_ApiR8"),
                (header, "NCR_CALL *NCR_HostCallback", "*NCR_HostCallback", "ABI linkage"),
                (header, "NCR_VALUE_OBJECT UINT32_C(5)", "NCR_VALUE_OBJECT UINT32_C(6)", "ABI macro"),
                (header, "NCR_CALLBACK_FAILED INT32_C(13)", "NCR_CALLBACK_FAILED INT32_C(12)", "ABI macro"),
                (header, "NCR_STAGE_RELEASE_REF", "NCR_STAGE_OBJECT", "ABI macro"),
                (contract / "ABI.md", "| release_ref |", "| release |", "ABI table mismatch"),
                (contract / "error-codes.md", "| 13 | NCR_CALLBACK", "| 14 | NCR_CALLBACK", "error catalog"),
                (samples[7], "sizeof(NCR_ApiR8)", "sizeof(NCR_ApiR7)", "ABI negotiation"),
                (samples[7], "->invoke_values(", "->invoke_i32(", "ABI mismatch"),
                (samples[7], "->release_ref(", "->close(", "ABI mismatch"),
                (header, "NCR_ApiR3 base;", "NCR_ApiR1 base;", "NCR_ApiR6"),
                (header, "uint32_t package_id", "uint64_t package_id", "NCR_ApiR6"),
                (header, "NCR_ApiR6 base;", "NCR_ApiR3 base;", "NCR_ApiR7"),
                (header, "uint64_t *request", "uint32_t *request", "NCR_ApiR7"),
                (header, "NCR_CloseReport *report", "NCR_CloseReport report", "NCR_ApiR7"),
                (header, "uint32_t producers;", "uint64_t producers;", "NCR_AsyncProgress"),
                (header, "uint32_t reserved[2]", "uint32_t reserved[1]", "NCR_CloseReport"),
                (header, "NCR_EVENT_CLOSED UINT32_C(4)", "NCR_EVENT_CLOSED UINT32_C(3)", "ABI macro"),
                (header, "NCR_STAGE_ADVANCE", "NCR_STAGE_FINISH", "ABI macro"),
                (contract / "ABI.md", "| seal_static |", "| seal |", "ABI table mismatch"),
                (contract / "ABI.md", "| start_timer |", "| schedule |", "ABI table mismatch"),
                (contract / "ABI.md", "| NCR_EVENT_RELEASED |", "| NCR_EVENT_CLOSED |", "event catalog"),
                (samples[4], "->seal_static(", "->seal(", "ABI mismatch"),
                (samples[4], "sizeof(NCR_ApiR6)", "sizeof(NCR_ApiR1)", "ABI negotiation"),
                (samples[5], "->cancel_timer(", "->cancel(", "ABI mismatch"),
                (samples[5], "NCR_ApiR7", "NCR_ApiR6", "ABI generation"),
                (samples[6], "sizeof(NCR_ApiR7)", "sizeof(NCR_ApiR6)", "ABI generation"),
                (samples[6], "->advance(", "->close(", "ABI mismatch"),
                (header, "NCR_CALL *close", "NCR_CALL *other", "ABI prefix"),
                (header, "NCR_WRONG_STATE = 4", "NCR_WRONG_STATE = 2", "duplicate ABI statuses"),
                (header, "uint32_t major;", "uint64_t major;", "NCR_Api"),
                (header, "NCR_Handle *context", "NCR_Handle context", "NCR_Api"),
                (header, "NCR_Api base;", "NCR_Api *base;", "NCR_ApiR1"),
                (header, "NCR_Api base;", "uint32_t extra; NCR_Api base;", "NCR_ApiR1"),
                (header, "const uint8_t *ptr", "uint8_t *ptr", "NCR_Bytes"),
                (header, "uint64_t steps", "uint32_t steps", "NCR_FailureInfo"),
                (header, "NCR_Bytes type_name, NCR_Bytes method_name",
                 "NCR_Bytes method_name, NCR_Bytes type_name", "NCR_ApiR1"),
                (header, "const int32_t *args", "const uint32_t *args", "NCR_ApiR1"),
                (header, "NCR_FailureInfo *info", "NCR_FailureInfo **info", "NCR_ApiR1"),
                (header, "NCR_CALL *seal", "NCR_CALL *load", "NCR_ApiR1"),
                (header, "const NCR_Api **api", "const NCR_ApiR1 **api", "ABI linkage"),
                (header, "uint64_t NCR_Handle", "int64_t NCR_Handle", "ABI linkage"),
                (header, "NCR_CALL __cdecl", "NCR_CALL __stdcall", "ABI linkage"),
                (header, 'extern "C"', 'extern "C++"', "ABI linkage"),
                (header, "NCR_Status NCR_CALL ncr_query",
                 "void extra(void); NCR_Status NCR_CALL ncr_query", "ABI linkage"),
                (header, "NCR_API_MAJOR UINT32_C(1)", "NCR_API_MAJOR UINT32_C(2)", "ABI macro"),
                (header, "NCR_FAILURE_VERSION UINT32_C(1)",
                 "NCR_FAILURE_VERSION INT32_C(1)", "ABI macro"),
                (header, "NCR_BAD_IMAGE INT32_C(5)", "NCR_BAD_IMAGE INT32_C(6)", "ABI macro"),
                (header, "NCR_STAGE_EXECUTE UINT32_C(9)",
                 "NCR_STAGE_EXECUTE UINT32_C(9) + 1", "ABI macro"),
                (header, "NCR_EFFECT_ENTERED UINT32_C(1)",
                 "NCR_EFFECT_ENTERED UINT32_C(2)", "ABI macro"),
                (header, "NCR_HEALTH_FAULTED", "NCR_HEALTH_LOST", "ABI macro"),
                (header, "NCR_DISPOSITION_CLOSE_ONLY", "NCR_DISPOSITION_CONTINUE", "ABI macro"),
                (contract / "ABI.md", "| diagnostic |", "| lost |", "ABI table mismatch"),
                (contract / "ABI.md", "| failure_info |", "| invoke_i32 |", "ABI table mismatch"),
                (contract / "error-codes.md", "| 9 | NCR_BUFFER", "| 8 | NCR_BUFFER", "error catalog"),
                (contract / "error-codes.md", "| 11 | NCR_OUT_OF_MEMORY",
                 "| 12 | NCR_OUT_OF_MEMORY", "error catalog"),
                (samples[0], "->close(", "->missing(", "ABI mismatch"),
                (samples[0], "->close(", "->seal(0); api->close(", "ABI mismatch"),
                (samples[1], "ncr_query(", "ncr_other(", "ABI mismatch"),
                (samples[1], "NCR_Api", "NCR_ApiR1", "ABI generation"),
                (samples[2], "NCR_ApiR1", "NCR_Api", "ABI generation"),
                (samples[2], "sizeof(NCR_ApiR1)", "sizeof(NCR_Api)", "ABI negotiation"),
                (samples[2], "failure_info(", "missing(/* ->failure_info( */", "ABI mismatch"),
                (samples[2], "ncr_query(", 'ncr_other("ncr_query(", ', "ABI negotiation"),
                (header, "NCR_ApiR1 base;", "NCR_Api base;", "NCR_ApiR3"),
                (header, "NCR_ApiR1 base;", "NCR_ApiR1 *base;", "NCR_ApiR3"),
                (header, "NCR_CALL *load_framework", "NCR_CALL *load", "NCR_ApiR3"),
                (header, "load_framework)(NCR_Handle context, NCR_Bytes pe",
                 "load_framework)(NCR_Handle context, NCR_Bytes *pe", "NCR_ApiR3"),
                (header, "NCR_MANAGED_EXCEPTION INT32_C(12)",
                 "NCR_MANAGED_EXCEPTION INT32_C(11)", "ABI macro"),
                (contract / "ABI.md", "| load_framework |", "| load |", "ABI table mismatch"),
                (contract / "error-codes.md", "| 12 | NCR_MANAGED_EXCEPTION",
                 "| 11 | NCR_MANAGED_EXCEPTION", "error catalog"),
                (samples[2], "->load(", "->load_framework(0); api->load(", "ABI mismatch"),
                (samples[3], "NCR_ApiR3", "NCR_ApiR1", "ABI generation"),
                (samples[3], "sizeof(NCR_ApiR3)", "sizeof(NCR_ApiR1)", "ABI negotiation"),
                (samples[3], "->load_framework(", "->load(/* ->load_framework( */", "ABI mismatch"),
                (samples[3], "->failure_info(", "->failure_missing(", "ABI mismatch"),
            ]
            # Exchange adjacent equal-width fields without changing the set of names.
            changes.extend([
                (header, "uint32_t il_offset;\n    uint32_t file_offset;",
                 "uint32_t file_offset;\n    uint32_t il_offset;", "NCR_FailureInfo"),
                (header, "uint32_t size;\n    uint32_t major;",
                 "uint32_t major;\n    uint32_t size;", "NCR_Api"),
            ])
            with patch.multiple(check_docs, ROOT=root, CONTRACT=contract, ABI_SAMPLES=samples):
                check_docs.check_kernel_abi()
                for path, before, after, reason in changes:
                    with self.subTest(file=path.name, mutation=before):
                        original = path.read_bytes()
                        source = path.read_text(encoding="utf-8")
                        self.assertIn(before, source)
                        path.write_text(source.replace(before, after), encoding="utf-8")
                        try:
                            with self.assertRaisesRegex(ValueError, reason):
                                check_docs.check_kernel_abi()
                        finally:
                            path.write_bytes(original)
                        check_docs.check_kernel_abi()


if __name__ == "__main__":
    unittest.main()
