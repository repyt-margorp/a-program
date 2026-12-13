# Abstraction Blocking Diagnostic

Source113's full default check reports an order-dependent raw-planning assertion
in `tests/abstraction.c`. The isolated diagnostic distinguishes conditional
planning from fresh native admission. It does not alter the engine or accept a
blocked producer. It confirms DONE planning and BLOCKED native admission in
O2/SAN, while a separate sole-candidate domain blocks planning itself. The
reviewed `test.patch` is now applied to the accepted test, retaining all146
allocation-failure and source-free replay controls. No engine/policy change
was made. The refined test and full default scope are being requalified;
see the active plan and `abstraction-blocking-review.json` evidence.
