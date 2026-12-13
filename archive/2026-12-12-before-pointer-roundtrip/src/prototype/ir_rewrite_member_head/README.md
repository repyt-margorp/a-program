# Withdrawn Conditional Member-Head Trial

The patch records the native73/source75 trial against the frozen native72/source74
baseline. It uses the existing conditional native head adapter and retains the
complete original code producer when constructing a member. It adds no logical
rule. Its valid, false and blocked producer controls and focused O2/SAN checks pass.

The unchanged isolated original qsr_partition_all remains pending at one million
work in both profiles, with peak RSS 14,706,504/14,709,492 KiB. The required resource
improvement was not demonstrated, so the trial is withdrawn from the active build.
This comparison does not prove there is no improvement at another bound.

The independently justified declarations.py test correction is retained separately:
all frozen native67 through native73 controls already accept the old supposedly
unsupported generative self-action, while foreign endpoints still reject.

This patch is a prototype, not an adopted implementation. Native73/source75 policy
identifiers belong to this exact trial and must not be reused for another strategy.
See doc/2026-10-27-ACC-QUICKSORT-RESTORATION-PLAN.md for the active work list.
