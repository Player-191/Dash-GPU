// v0.8 development: minimal programmable shader core.
// 64 x 24-bit program memory, 32 x 24-bit signed Q12.12 registers.
// Instruction: [23:20] op, [19:15] rd, [14:10] ra, [9:5] rb, [4:0] rc.
// Ops: 0 NOP, 1 MOV rd=ra, 2 ADD, 3 SUB, 4 MUL rd=(ra*rb)>>>12,
//      5 MAD rd=((ra*rb)>>>12)+rc, 6 MIN, 7 MAX, 8 HALT.
// Registers 16..31 are host-writable uniforms (R16..R31); 0..3 are loaded
// from in0..in3 on start; results are read from R8..R12 (o0..o4).
module shader_core(
 input logic clk, reset,
 input logic pwe, input logic [5:0] paddr, input logic [23:0] pdata,
 input logic uwe, input logic [4:0] uaddr, input logic [23:0] udata,
 input logic start, input logic [5:0] entry,
 input logic signed [23:0] in0,in1,in2,in3,
 output logic signed [23:0] o0,o1,o2,o3,o4,
 output logic busy, done
);
 logic [23:0] prog[0:63];
 logic signed [23:0] regs[0:31];
 logic [5:0] pc;
 wire [23:0] ins=prog[pc];
 wire [3:0] op=ins[23:20];
 wire [4:0] rd=ins[19:15], ra=ins[14:10], rb=ins[9:5], rc=ins[4:0];
 wire signed [23:0] A=regs[ra], B=regs[rb], C=regs[rc];
 wire signed [47:0] prod=A*B;
 wire signed [47:0] mqs=prod>>>12;
 wire signed [23:0] mq=mqs[23:0];
 logic signed [23:0] res;
 always_comb begin
   case(op)
     4'd1: res=A;
     4'd2: res=24'(A+B);
     4'd3: res=24'(A-B);
     4'd4: res=mq[23:0];
     4'd5: res=24'(mq[23:0]+C);
     4'd6: res=(A<B)?A:B;
     4'd7: res=(A>B)?A:B;
     default: res=24'sd0;
   endcase
 end
 wire [4:0] uridx=(uaddr<5'd4)?(5'd4+uaddr):(5'd12+uaddr);
 always_ff @(posedge clk) begin
   done<=1'b0;
   if(pwe && !busy) prog[paddr]<=pdata;
   if(uwe && !busy && uaddr<5'd20) regs[uridx]<=24'(udata);
   if(reset) begin busy<=1'b0; pc<=0; end
   else if(start && !busy) begin
     regs[0]<=in0; regs[1]<=in1; regs[2]<=in2; regs[3]<=in3;
     pc<=entry; busy<=1'b1;
   end else if(busy) begin
     if(op==4'd8) begin done<=1'b1; busy<=1'b0; end
     else begin
       if(op!=4'd0) regs[rd]<=res;
       if(pc==6'd63) begin done<=1'b1; busy<=1'b0; end
       else pc<=pc+1'b1;
     end
   end
 end
 assign o0=regs[8]; assign o1=regs[9]; assign o2=regs[10]; assign o3=regs[11]; assign o4=regs[12];
endmodule
