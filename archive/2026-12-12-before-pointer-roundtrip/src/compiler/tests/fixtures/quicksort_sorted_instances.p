// Instantiate the original universal theorem at actual Bool and Nat inputs.
#import Bool;
#import Nat;
#import List;
#import quickSort;
#import general_sorted;
#import general_decision;
#import quick_correct_existing;

bool_input := (List Bool).cons Bool.true ((List Bool).cons Bool.false ((List Bool).cons Bool.true (List Bool).nil));
nat_input := (List Nat).cons (Nat.succ (Nat.succ Nat.zero)) ((List Nat).cons Nat.zero ((List Nat).cons (Nat.succ Nat.zero) (List Nat).nil));

bool_case := \R:Bool->Bool->@ => \le:Bool->Bool->Bool =>
	\trans:(x:Bool)->(y:Bool)->R x y->(z:Bool)->R y z->R x z => \refl:(x:Bool)->R x x =>
	\decide:(x:Bool)->(y:Bool)->general_decision Bool R x y (le x y) =>
	quick_correct_existing Bool R (&le) trans refl decide bool_input;
bool_case :: (R:Bool->Bool->@)->(le:Bool->Bool->Bool)->
	(trans:(x:Bool)->(y:Bool)->R x y->(z:Bool)->R y z->R x z)->(refl:(x:Bool)->R x x)->
	(decide:(x:Bool)->(y:Bool)->general_decision Bool R x y (le x y))->
	general_sorted Bool R (quickSort Bool (&le) bool_input);

nat_case := \R:Nat->Nat->@ => \le:Nat->Nat->Bool =>
	\trans:(x:Nat)->(y:Nat)->R x y->(z:Nat)->R y z->R x z => \refl:(x:Nat)->R x x =>
	\decide:(x:Nat)->(y:Nat)->general_decision Nat R x y (le x y) =>
	quick_correct_existing Nat R (&le) trans refl decide nat_input;
nat_case :: (R:Nat->Nat->@)->(le:Nat->Nat->Bool)->
	(trans:(x:Nat)->(y:Nat)->R x y->(z:Nat)->R y z->R x z)->(refl:(x:Nat)->R x x)->
	(decide:(x:Nat)->(y:Nat)->general_decision Nat R x y (le x y))->
	general_sorted Nat R (quickSort Nat (&le) nat_input);
