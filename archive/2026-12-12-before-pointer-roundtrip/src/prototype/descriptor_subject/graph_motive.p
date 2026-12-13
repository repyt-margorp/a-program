list_type := \a_type:@=>@{ nil:*; cons:a_type->*->*; };
copy := \a_type:@=>\xs:list_type a_type=>xs
	@nil=>(list_type a_type).nil
	@cons head tail=>(list_type a_type).cons head tail;
graph := @copy;
use := \a_type:@=>\xs:list_type a_type=>\ys:list_type a_type=>\p:graph a_type xs ys=>p
	@(b_type input output self=>(original:list_type b_type)->list_type b_type)
	@case0 b_type=>(\original:list_type b_type=>original)
	@case1 b_type head tail=>(\original:list_type b_type=>original);
use :: (a_type:@)->(xs:list_type a_type)->(ys:list_type a_type)->graph a_type xs ys->
	(original:list_type a_type)->list_type a_type;
