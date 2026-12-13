// Indexed projections used by the archived actual-result QuickSort proof.
// Explicit type-code motives make every branch checkable by ordinary induction.
// Original omitted-motive and missing-branch inference remains separate work.
#import Nat;
#import Bool;
#import List;
#import SizedList;

qsr_All := \A:@ => \P:A->@ => @\xs:List A => {
	nil:* (List A).nil;
	cons:(h:A)->(t:List A)->P h->* t->* ((List A).cons h t);
};
qsr_SizedAll := \A:@ => \P:A->@ => @\n:Nat => @\xs:SizedList A n => {
	nil:* Nat.zero (SizedList A).nil;
	cons:(n:Nat)->(h:A)->(t:SizedList A n)->P h->* n t->
		* (Nat.succ n) ((SizedList A).cons n h t);
};

qsr_all_head := \A:@ => \P:A->@ => \h:A => \t:List A =>
	\p:qsr_All A P ((List A).cons h t) =>
	p @(values self => (values @(value => @)
		@nil => Nat @cons head tail => P head))
	@nil => Nat.zero @cons head tail ph pt => ph;
qsr_all_head :: (A:@)->(P:A->@)->(h:A)->(t:List A)->
	qsr_All A P ((List A).cons h t)->P h;

qsr_all_tail := \A:@ => \P:A->@ => \h:A => \t:List A =>
	\p:qsr_All A P ((List A).cons h t) =>
	p @(values self => (values @(value => @)
		@nil => Nat @cons head tail => qsr_All A P tail))
	@nil => Nat.zero @cons head tail ph pt => pt;
qsr_all_tail :: (A:@)->(P:A->@)->(h:A)->(t:List A)->
	qsr_All A P ((List A).cons h t)->qsr_All A P t;

qsr_sized_head := \A:@ => \P:A->@ => \n:Nat => \h:A =>
	\t:SizedList A n => \p:qsr_SizedAll A P (Nat.succ n) ((SizedList A).cons n h t) =>
	p @(size values self => (values @(at value => @)
		@nil => Nat @cons k head tail => P head))
	@nil => Nat.zero @cons k head tail ph pt => ph;
qsr_sized_head :: (A:@)->(P:A->@)->(n:Nat)->(h:A)->(t:SizedList A n)->
	qsr_SizedAll A P (Nat.succ n) ((SizedList A).cons n h t)->P h;

qsr_sized_tail := \A:@ => \P:A->@ => \n:Nat => \h:A =>
	\t:SizedList A n => \p:qsr_SizedAll A P (Nat.succ n) ((SizedList A).cons n h t) =>
	p @(size values self => (values @(at value => @)
		@nil => Nat @cons k head tail => qsr_SizedAll A P k tail))
	@nil => Nat.zero @cons k head tail ph pt => pt;
qsr_sized_tail :: (A:@)->(P:A->@)->(n:Nat)->(h:A)->(t:SizedList A n)->
	qsr_SizedAll A P (Nat.succ n) ((SizedList A).cons n h t)->qsr_SizedAll A P n t;

predicate := \b:Bool => Nat;
tail_values := (List Bool).cons Bool.false (List Bool).nil;
tail_proof := (qsr_All Bool (&predicate)).cons Bool.false (List Bool).nil Nat.zero
	(qsr_All Bool (&predicate)).nil;
list_proof := (qsr_All Bool (&predicate)).cons Bool.true tail_values
	(Nat.succ Nat.zero) tail_proof;
main := qsr_all_head Bool (&predicate) Bool.true tail_values list_proof;
main :: Nat;
expected := Nat.succ Nat.zero;
tail_result := qsr_all_tail Bool (&predicate) Bool.true tail_values list_proof;
tail_expected := tail_proof;

sized_proof := (qsr_SizedAll Bool (&predicate)).cons Nat.zero Bool.true (SizedList Bool).nil
	(Nat.succ Nat.zero) (qsr_SizedAll Bool (&predicate)).nil;
sized_head := qsr_sized_head Bool (&predicate) Nat.zero Bool.true (SizedList Bool).nil sized_proof;
sized_head :: Nat;
sized_tail := qsr_sized_tail Bool (&predicate) Nat.zero Bool.true (SizedList Bool).nil sized_proof;
sized_tail_expected := (qsr_SizedAll Bool (&predicate)).nil;
