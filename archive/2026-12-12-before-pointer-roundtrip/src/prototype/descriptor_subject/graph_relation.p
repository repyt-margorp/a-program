list_type := \a_type:@=>@{ nil:*; cons:a_type->*->*; };
copy := \a_type:@=>\xs:list_type a_type=>xs
	@nil=>(list_type a_type).nil
	@cons head tail=>(list_type a_type).cons head tail;
graph := @copy;
mark := \a_type:@=>@\xs:list_type a_type=>{
	nil:* (list_type a_type).nil;
	cons:(head:a_type)->(tail:list_type a_type)->* ((list_type a_type).cons head tail);
};
use := \a_type:@=>\xs:list_type a_type=>\ys:list_type a_type=>\p:graph a_type xs ys=>p
	@(input output self=>mark a_type input->list_type a_type)
	@case0=>(\e:mark a_type (list_type a_type).nil=>(list_type a_type).nil)
	@case1 head tail=>(\e:mark a_type ((list_type a_type).cons head tail)=>(list_type a_type).nil);
use :: (a_type:@)->(xs:list_type a_type)->(ys:list_type a_type)->graph a_type xs ys->
	mark a_type xs->list_type a_type;
