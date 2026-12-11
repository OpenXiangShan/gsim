%{
  #include <iostream>
  #include "common.h"
  #include "syntax.hh"
  #include "Parser.h"

int p_stoi(const char* str);
//   int  yylex (yy::parser::value_type* yylval);
%}

%language "c++"
%require "3.2"

%define api.parser.class {Syntax}
%define api.namespace {Parser}
%define parse.error verbose
%parse-param {Lexical* scanner}

%code requires
{
    namespace Parser {
        class Lexical;
    } // namespace calc
}

%code
{
    #define synlineno() scanner->lineno()
    #define yylex(x) scanner->lex(x)
    // #define yylex(x) scanner->lex_debug(x)
    #define newPNode(...)         scanner->arena->newPNode(__VA_ARGS__)
    #define newPNodeWithInfo(...) scanner->arena->newPNodeWithInfo(__VA_ARGS__)
    #define newPList(...)         scanner->arena->newPList(__VA_ARGS__)
}

%union {
  const char* name;
  const char* strVal;
  const char* typeGround;
  const char* typeAggregate;
  const char* typeOP;
  const char* typeRUW;
  int         intVal;
  PNode*      pnode;
  PList*      plist;
}

/* token */
%token <name> ID
%token <strVal> INT RINT String
%token DoubleLeft "<<"
%token DoubleRight ">>"
%token <typeGround> Clock Reset IntType anaType FixedType AsyReset Probe ProbeType
/* %token <intVal> IntVal */

%token <typeOP> E2OP E1OP E1I1OP E1I2OP  
%token <typeRUW> Ruw
%token <strVal> Info
%token Flip Mux Validif Invalidate Mem SMem CMem Wire Reg RegReset Inst Of Node Attach
%token When Else Stop Printf Skip Input Output Assert
%token Module Extmodule Defname Parameter Intmodule Intrinsic Circuit Connect Public
%token Define Const
%token Firrtl Version INDENT DEDENT
%token RightArrow "=>"
%token Leftarrow "<-"
%token DataType Depth ReadLatency WriteLatency ReadUnderwrite Reader Writer Readwriter Write Read Infer Rdwr Mport
%token Layer Layerblock
%token Cat
/* internal node */
%type <intVal> width
%type <plist> cir_mods fields
%type <pnode> module extmodule ports statements port type statement when_else param exprs params layer_decl layer_children layer_output layer_block cat_args layerblock_stmt
%type <pnode> chirrtl_memory chirrtl_memory_datatype chirrtl_memory_port
%type <pnode> reference expr primop_2expr primop_1expr primop_1expr1int primop_1expr2int
%type <pnode> field type_aggregate type_ground circuit
%type <strVal> info ALLID ext_defname intrinsic_params intrinsic_param_list intrinsic_param
/* %token <pnode> */

%nonassoc LOWER_THAN_ELSE
%nonassoc Else


%%
/* remove version */
circuit: version Circuit ALLID ':' annotations info INDENT cir_mods DEDENT { scanner->root = newPNodeWithInfo(P_CIRCUIT, synlineno(), $info, $ALLID); scanner->list = $cir_mods; (void)yynerrs_; }
  | INDENT cir_mods DEDENT { scanner->list = $cir_mods; }
  ;
ALLID: ID {$$ = $1; }
    | Inst { $$ = "inst"; }
    | Printf { $$ = "printf"; }
    | Assert { $$ = "assert"; }
    | Mem { $$ = "mem"; }
    | Of { $$ = "of"; }
    | Reg { $$ = "reg"; }
    | Input { $$ = "input"; }
    | Output { $$ = "output"; }
    | Invalidate { $$ = "invalidate"; }
    | Mux { $$ = "mux"; }
    | Stop { $$ = "stop"; }
    | Depth {$$ = "depth"; }
    | Skip {$$ = "skip"; }
    | Write {$$ = "write"; }
    | Writer {$$ = "writer"; }
    | Read {$$ = "read"; }
    | Reader {$$ = "reader"; }
    | Version {$$ = "version"; }
    | Probe {$$ = "probe"; }
    | Module { $$ = "module"; }
    | Const { $$ = "const"; }
    | Layer { $$ = "layer"; }
    ;
/* Fileinfo communicates Chisel source file and line/column info */
info:               { $$ = NULL;}
    | Info          { $$ = $1;}
    ;
/* type definition */
width:                { $$ = -1; } /* infered width */
    | '<' INT '>'     { $$ = p_stoi($INT); }
    ;
binary_point:
    | "<<" INT ">>"   { TODO(); }
    ;
type_ground: Clock              { $$ = newPNode(P_Clock, synlineno()); }
    | Reset                     { $$ = newPNode(P_RESET, synlineno()); $$->setWidth(1); $$->setSign(0);}
    | AsyReset                  { $$ = newPNode(P_ASYRESET, synlineno()); $$->setWidth(1); $$->setSign(0);}
    | IntType width             { $$ = newPNode(P_INT_TYPE, synlineno(), $IntType); $$->setWidth($width); $$->setSign($IntType[0] == 'S'); }
    | ProbeType '<' IntType '>' { $$ = newPNode(P_INT_TYPE, synlineno(), $IntType); $$->setWidth(-1); $$->setSign($IntType[0] == 'S'); }
    | ProbeType '<' IntType width '>' { $$ = newPNode(P_INT_TYPE, synlineno(), $IntType); $$->setWidth($width); $$->setSign($IntType[0] == 'S'); }
    | ProbeType '<' IntType '<' INT ">>" { $$ = newPNode(P_INT_TYPE, synlineno(), $IntType); $$->setWidth(p_stoi($INT)); $$->setSign($IntType[0] == 'S'); }
    | anaType width             { TODO(); }
    | FixedType width binary_point  { TODO(); }
    ;
fields:                      { $$ = newPList(); }
    | fields[list] ',' field { $$ = $list; $$->append($field); }
    | field                  { $$ = newPList($1); }
    ;
type_aggregate: '{' fields '}'  { $$ = newPNode(P_AG_FIELDS, synlineno()); $$->appendChildList($fields); }
    | type '[' INT ']'          { $$ = newPNode(P_AG_ARRAY, synlineno(), nullptr, {$type}); $$->appendExtraInfo($INT); }
    ;
field: ALLID ':' type      { $$ = newPNode(P_FIELD, synlineno(), $ALLID, {$type}); }
    | Flip ALLID ':' type  { $$ = newPNode(P_FLIP_FIELD, synlineno(), $ALLID, {$type}); }
    ;
type: type_ground         { $$ = $1; }
    | Const type_ground   { $$ = $type_ground; }
    | type_aggregate      { $$ = $1; }
    | Const type_aggregate { $$ = $type_aggregate; }
    ;
/* primitive operations */
primop_2expr: E2OP expr[lhs] ',' expr[rhs] ')' { $$ = newPNode(P_2EXPR, synlineno(), $E2OP, {$lhs, $rhs}); }
    ;
primop_1expr: E1OP expr ')' { $$ = newPNode(P_1EXPR, synlineno(), $E1OP, {$expr}); }
    ;
primop_1expr1int: E1I1OP expr ',' INT ')' { $$ = newPNode(P_1EXPR1INT, synlineno(), $E1I1OP, {$expr}); $$->appendExtraInfo($INT); }
    ;
primop_1expr2int: E1I2OP expr ',' INT[hi] ',' INT[lo] ')' { $$ = newPNode(P_1EXPR2INT, synlineno(), $E1I2OP, {$expr}); $$->appendExtraInfo($hi); $$->appendExtraInfo($lo); }
    ;
/* expression definitions */
exprs:                      { $$ = newPNode(P_EXPRS, synlineno());}
    | exprs[list] ',' expr  { $$ = $list; $$->appendChild($expr); }
    ;
cat_args: expr[lhs] ',' expr[rhs] { $$ = newPNode(P_2EXPR, synlineno(), "cat", {$lhs, $rhs}); }
    | cat_args[lhs] ',' expr      { $$ = newPNode(P_2EXPR, synlineno(), "cat", {$lhs, $expr}); }
    ;
expr: IntType width '(' ')'     { $$ = newPNode(P_EXPR_INT_NOINIT, synlineno(), $IntType); $$->setWidth($width); $$->setSign($IntType[0] == 'S');}
    | IntType width '(' INT ')' { $$ = newPNode(P_EXPR_INT_INIT, synlineno(), $IntType); $$->setWidth($width); $$->setSign($IntType[0] == 'S'); $$->appendExtraInfo($INT);}
    | IntType width '(' RINT ')'{ $$ = newPNode(P_EXPR_INT_INIT, synlineno(), $IntType); $$->setWidth($width); $$->setSign($IntType[0] == 'S'); $$->appendExtraInfo($RINT);}
    | reference { $$ = $1; }
    | Mux '(' expr[cond] ',' expr[tval] ',' expr[fval] ')' { $$ = newPNode(P_EXPR_MUX, synlineno(), nullptr, {$cond, $tval, $fval}); }
    | Validif '(' expr ',' expr[val] ')' { $$ = $val; }
    | primop_2expr  { $$ = $1; }
    | primop_1expr  { $$ = $1; }
    | primop_1expr1int  { $$ = $1; }
    | primop_1expr2int  { $$ = $1; }
    | Cat cat_args ')'  { $$ = $cat_args; }
    ;
reference: ALLID  { $$ = newPNode(P_REF, synlineno(), $1); }
    | reference[ref] '.' ALLID    { $$ = $ref; $ref->appendChild(newPNode(P_REF_DOT, synlineno(), $ALLID)); }
    | reference[ref] '[' INT ']'  { $$ = $ref; $ref->appendChild(newPNode(P_REF_IDX_INT, synlineno(), $INT)); }
    | reference[ref] '[' expr ']' { $$ = $ref; $ref->appendChild(newPNode(P_REF_IDX_EXPR, synlineno(), nullptr, {$expr})); }
    ;

/* CHIRRTL Memory */
chirrtl_memory_datatype: type { $$ = newPNode(P_DATATYPE, synlineno(), nullptr, {$1}); }
                       ;

/* The read-under-write annotation is separated from the data type by a comma. */
chirrtl_memory : SMem ALLID[name] ':' chirrtl_memory_datatype ',' Ruw info { $$ = newPNodeWithInfo(P_SEQ_MEMORY , synlineno(), $info, $name, {$chirrtl_memory_datatype}); $$->appendExtraInfo($Ruw); }
               | SMem ALLID[name] ':' chirrtl_memory_datatype Ruw info { $$ = newPNodeWithInfo(P_SEQ_MEMORY , synlineno(), $info, $name, {$chirrtl_memory_datatype}); $$->appendExtraInfo($Ruw); }
               | SMem ALLID[name] ':' chirrtl_memory_datatype info     { $$ = newPNodeWithInfo(P_SEQ_MEMORY , synlineno(), $info, $name, {$chirrtl_memory_datatype}); }
               | CMem ALLID[name] ':' chirrtl_memory_datatype info     { $$ = newPNodeWithInfo(P_COMB_MEMORY, synlineno(), $info, $name, {$chirrtl_memory_datatype}); }
               ;

chirrtl_memory_port: Write Mport ALLID[name] '=' ALLID[memName] '[' expr[addr] ']' ',' expr[clock] info { $$ = newPNodeWithInfo(P_WRITE, synlineno(), $info, $name, {$addr, $clock}); $$->appendExtraInfo($memName); }
                   | Read  Mport ALLID[name] '=' ALLID[memName] '[' expr[addr] ']' ',' expr[clock] info { $$ = newPNodeWithInfo(P_READ , synlineno(), $info, $name, {$addr, $clock}); $$->appendExtraInfo($memName); }
                   | Infer Mport ALLID[name] '=' ALLID[memName] '[' expr[addr] ']' ',' expr[clock] info { $$ = newPNodeWithInfo(P_INFER, synlineno(), $info, $name, {$addr, $clock}); $$->appendExtraInfo($memName); }
                   | Rdwr  Mport ALLID[name] '=' ALLID[memName] '[' expr[addr] ']' ',' expr[clock] info { $$ = newPNodeWithInfo(P_READWRITER, synlineno(), $info, $name, {$addr, $clock}); $$->appendExtraInfo($memName); }
                   ;

intrinsic_params:
    { $$ = NULL; }
    | '<' intrinsic_param_list '>' { $$ = $intrinsic_param_list; }
    ;

intrinsic_param_list:
    intrinsic_param { $$ = $1; }
    | intrinsic_param_list[prev] ',' intrinsic_param
        {
            /* Propagate whichever intrinsic_param is non-NULL.
             * If both are non-NULL (e.g., multiple 'format' params), prefer the last one. */
            if ($prev && $intrinsic_param)
                $$ = $intrinsic_param;
            else if ($prev)
                $$ = $prev;
            else
                $$ = $intrinsic_param;
        }
    ;

intrinsic_param:
    ID '=' String { $$ = (strcmp($ID, "format") == 0) ? $String : NULL; }
    | ID '=' INT { $$ = NULL; }
    | ID '=' ID { $$ = NULL; }
    ;

/* statements */
references:
    | references reference { TODO(); }
    ;
statements: { $$ = newPNode(P_STATEMENTS, synlineno()); }
    | statements[list] statement { $$ = $list; $list->appendChild($statement); }
    ;
when_else:  %prec LOWER_THAN_ELSE { $$ = newPNode(P_STATEMENTS, synlineno()); }
    | Else ':' INDENT statements DEDENT { $$ = $statements; }
    ;
statement: Wire ALLID ':' type info    { $$ = newPNodeWithInfo(P_WIRE_DEF, $type->lineno, $info, $ALLID, {$type}); }
    | Reg      ALLID[name] ':' type ',' expr[clock] info  { $$ = newPNodeWithInfo(P_REG_DEF, $type->lineno, $info, $name, {$type, $clock}); }
    | RegReset ALLID[name] ':' type ',' expr[clock] ',' expr[resetCond] ',' expr[resetVal] info { $$ = newPNodeWithInfo(P_REG_RESET_DEF, $type->lineno, $info, $name, {$type, $clock, $resetCond, $resetVal}); }
    | chirrtl_memory      { $$ = $1; }
    | chirrtl_memory_port { $$ = $1; }
    | Inst ALLID[instName] Of ALLID[modName] info    { $$ = newPNodeWithInfo(P_INST, synlineno(), $info, $instName); $$->appendExtraInfo($modName); }
    | Node ALLID '=' expr info { $$ = newPNodeWithInfo(P_NODE, synlineno(), $info, $ALLID, {$expr}); }
    | Connect reference ',' expr info { $$ = newPNodeWithInfo(P_CONNECT, $reference->lineno, $info, nullptr, {$reference, $expr}); }
    | Connect reference ',' Read '(' expr ')' info { $$ = newPNodeWithInfo(P_CONNECT, $reference->lineno, $info, nullptr, {$reference, $expr}); }
    | reference "<-" expr info  { $$ = newPNodeWithInfo(P_PAR_CONNECT, $reference->lineno, $info, nullptr, {$reference, $expr}); }
    | Invalidate reference info { $$ = newPNode(P_INVALID, synlineno()); $$->setWidth(1); $$ = newPNodeWithInfo(P_CONNECT, $reference->lineno, $info, nullptr, {$reference, $$}); }
    | Define reference '=' Probe '(' expr ')' info { $$ = newPNodeWithInfo(P_CONNECT, synlineno(), $info, nullptr, {$reference, $expr}); }
    | Define reference '=' expr info { $$ = newPNodeWithInfo(P_CONNECT, synlineno(), $info, nullptr, {$reference, $expr}); }
    | Attach '(' references ')' info { TODO(); }
    | When expr ':' info INDENT statements DEDENT when_else   { $$ = newPNodeWithInfo(P_WHEN, $expr->lineno, $info, nullptr, {$expr, $statements, $when_else}); } /* expected newline before statement */
    | Stop '(' expr[clock] ',' expr[en] ',' INT ')' info   { $$ = newPNodeWithInfo(P_STOP, synlineno(), $info, nullptr, {$clock, $en}); $$->appendExtraInfo($INT); }
    | Stop '(' expr[clock] ',' expr[en] ',' INT ')' ':' ALLID info   { $$ = newPNodeWithInfo(P_STOP, synlineno(), $info, $ALLID, {$clock, $en}); $$->appendExtraInfo($INT); }
    | Printf '(' expr[clock] ',' expr[en] ',' String exprs ')' ':' ALLID info { $$ = newPNodeWithInfo(P_PRINTF, synlineno(), $info, $ALLID, {$clock, $en, $exprs}); $$->appendExtraInfo($String); }
    | Printf '(' expr[clock] ',' expr[en] ',' String exprs ')' info    { $$ = newPNodeWithInfo(P_PRINTF, synlineno(), $info, nullptr, {$clock, $en, $exprs}); $$->appendExtraInfo($String); }
    | Assert '(' expr[clock] ',' expr[pred] ',' expr[en] ',' String ')' ':' ALLID info { $$ = newPNodeWithInfo(P_ASSERT, synlineno(), $info, $ALLID, {$clock, $pred, $en}); $$->appendExtraInfo($String); }
    | Assert '(' expr[clock] ',' expr[pred] ',' expr[en] ',' String ')' info { $$ = newPNodeWithInfo(P_ASSERT, synlineno(), $info, nullptr, {$clock, $pred, $en}); $$->appendExtraInfo($String); }
    | Intrinsic '(' ALLID intrinsic_params ',' expr[clock] ',' expr[pred] ',' expr[en] exprs ')' info {
        // Since 5.0 Chisel use circt_chisel_ifelsefatal instead of FIRRTL.assert for assert since later has a companion assume
        // This only makes different in formal verification so we can treat it as FIRRTL.assert.
        if (strcmp($ALLID, "circt_chisel_ifelsefatal") == 0) {
          const char* msg = $intrinsic_params ? $intrinsic_params : "\"circt_chisel_ifelsefatal\"";
          $$ = newPNodeWithInfo(P_ASSERT, synlineno(), $info, nullptr, {$clock, $pred, $en, $exprs});
          $$->appendExtraInfo(msg);
        } else {
          // TODO: Returning NULL for unrecognized intrinsics could lead to issues if the parser
          // or AST processing doesn't properly handle NULL statement nodes. This should be
          // investigated and fixed - either by ensuring all call sites handle NULL properly,
          // or by returning an appropriate node type instead.
          $$ = NULL;
        }
      }
    | layerblock_stmt { $$ = $1; }
    | Skip info { $$ = NULL; }
    ;
/* module definitions */
port: Input ALLID ':' type info    { $$ = newPNodeWithInfo(P_INPUT, synlineno(), $info, $ALLID, {$type}); }
    | Output ALLID ':' type info   { $$ = newPNodeWithInfo(P_OUTPUT, synlineno(), $info, $ALLID, {$type}); }
    ;
ports:  { $$ = newPNode(P_PORTS); }
    | ports[list] port    { $$ = $list; $$->appendChild($port); }
    ;
opt_public:   {}
    | Public  {}
    ;
module: opt_public Module ALLID ':' info INDENT ports statements DEDENT { $$ = newPNodeWithInfo(P_MOD, synlineno(), $info, $ALLID, {$ports, $statements}); }
    ;
ext_defname:                       { $$ = ""; }
    | Defname '=' ALLID            { $$ = $ALLID; }
    ;
params:                            { $$ = newPNode(P_PARAMS); }
    | params[list] param           { $$ = $list; $$->appendChild($param); }
    ;
param: Parameter ALLID '=' String  { $$ = newPNode(P_PARAM_STR, synlineno(), $ALLID); $$->appendExtraInfo($String); }
    | Parameter ALLID '=' INT      { $$ = newPNode(P_PARAM_INT, synlineno(), $ALLID); $$->appendExtraInfo($INT); }
    ;
extmodule: Extmodule ALLID ':' info INDENT ports ext_defname params DEDENT  { $$ = newPNodeWithInfo(P_EXTMOD, synlineno(), $info, $ALLID, {$ports, $params}); $$->appendExtraInfo($ext_defname); }
    ;
intmodule: Intmodule ALLID ':' info INDENT ports Intrinsic '=' ALLID params DEDENT	{ TODO(); }
		;
/* in-line anotations */
member:
      String ':' String {}
    | String ':' ALLID {}
    | String ':' INT {}
    | String ':' json {}
    | String ':' json_array {}
    ;
members:
    | member             {}
    | member ',' members {}
    ;
Strings: String             {}
    | String ',' Strings     {}
    ;
json: '{' '}'  {}
    | '{' INDENT members DEDENT '}' {}
    | '[' INDENT Strings DEDENT ']' {}
    ;
jsons: json            {}
     | json ',' jsons  {}
     ;
json_array: '[' INDENT jsons DEDENT ']' { }
		;
annotations: 
		| '%' '[' json_array ']' { }
		;
/* version definition */
version: Firrtl Version INT '.' INT '.' INT { }
		;
cir_mods:                          { $$ = newPList(); }
		| cir_mods[list] module    { $$ = $list; $$->append($module); }
		| cir_mods[list] extmodule { $$ = $list; $$->append($extmodule); }
		| cir_mods layer_decl      { $$ = $1; }
		| cir_mods intmodule       { TODO(); } // TODO
		;

layer_decl:
    Layer ALLID ',' ALLID layer_output ':' info layer_block { $$ = NULL; }
    ;

layerblock_stmt:
    Layerblock ALLID ':' info INDENT statements DEDENT { $$ = $statements; }
    ;

layer_output:
    { $$ = NULL; }
    | ',' String { $$ = NULL; }
    ;

layer_children:
    { $$ = NULL; }
    | layer_children layer_decl { $$ = NULL; }
    ;

layer_block:
    INDENT layer_children DEDENT { $$ = NULL; }
    | { $$ = NULL; }
    ;

%%

void Parser::Syntax::error(const std::string& msg) {
    auto Line = scanner->lineno();
    auto UnexpectedToken = std::string(scanner->YYText());
    std::cerr << "Error at line " << Line << ": " << msg 
          << " (unexpected token: '" << UnexpectedToken << "')." << std::endl;
    exit(EXIT_FAILURE);
}
