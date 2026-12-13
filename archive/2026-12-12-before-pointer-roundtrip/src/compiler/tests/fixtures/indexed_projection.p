// The archived All projections, with their original omitted motives/branches.
// Distinct head and tail witnesses make field or proof erasure observable.
Nat := @{zero:*;succ:*->*;};
List := \A:@ => @{nil:*;cons:A->*->*;};
All := \A:@ => \P:A->@ => @\xs:List A => {
	nil:* (List A).nil;
	cons:(h:A)->(t:List A)->P h->* t->* ((List A).cons h t);
};
head := \A:@ => \P:A->@ => \h:A => \t:List A =>
	\p:All A P ((List A).cons h t) => p @cons x xs ph pt => ph;
head :: (A:@)->(P:A->@)->(h:A)->(t:List A)->
	All A P ((List A).cons h t)->P h;
tail := \A:@ => \P:A->@ => \h:A => \t:List A =>
	\p:All A P ((List A).cons h t) => p @cons x xs ph pt => pt;
tail :: (A:@)->(P:A->@)->(h:A)->(t:List A)->
	All A P ((List A).cons h t)->All A P t;
predicate := \n:Nat => Nat;
rest := (List Nat).cons Nat.zero (List Nat).nil;
rest_proof := (All Nat (&predicate)).cons Nat.zero (List Nat).nil Nat.zero
	(All Nat (&predicate)).nil;
evidence := (All Nat (&predicate)).cons (Nat.succ Nat.zero) rest
	(Nat.succ Nat.zero) rest_proof;
main := head Nat (&predicate) (Nat.succ Nat.zero) rest evidence;
main :: Nat;
expected := Nat.succ Nat.zero;
wrong := Nat.zero;
tail_result := tail Nat (&predicate) (Nat.succ Nat.zero) rest evidence;
tail_expected := rest_proof;
