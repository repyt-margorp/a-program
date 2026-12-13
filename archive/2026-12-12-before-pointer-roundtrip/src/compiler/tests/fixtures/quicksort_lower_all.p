// Exact archived lower-partition All-preservation lemma.
// The supplied native interface is untrusted and belongs to one declaration world.
#import Nat;
#import LT;
#import SizedList;
#import Partition;
#import partitionLower;
#import qsr_SizedAll;
#import qsr_PartAll;

qsr_lower_all := \A:@ => \P:A->@ => \h:A => \n:Nat => \ph:P h => \parts:Partition A n =>
	\prior:qsr_PartAll A P n parts => prior
	@(value self => qsr_PartAll A P (Nat.succ n) (partitionLower A h n value))
	@parts l left r right lb rb pl pr =>
		(qsr_PartAll A P (Nat.succ n)).parts (Nat.succ l) ((SizedList A).cons l h left) r right
			(LT.lift l (Nat.succ n) lb) (LT.weakenRight r (Nat.succ n) rb)
			((qsr_SizedAll A P).cons l h left ph pl) pr;
qsr_lower_all :: (A:@)->(P:A->@)->(h:A)->(n:Nat)->P h->(parts:Partition A n)->
	qsr_PartAll A P n parts->qsr_PartAll A P (Nat.succ n) (partitionLower A h n parts);

