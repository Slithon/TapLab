package ua.uzh.taplab;

import java.util.Arrays;
import javax.crypto.Mac;
import javax.crypto.spec.SecretKeySpec;
import static ua.uzh.taplab.Wire.*;

/** Session-local HMAC chain. Never send the key or a reusable password. */
final class Rounds {
    private Mac mac;
    private final byte[] nonce=new byte[16];
    final byte[] previous=new byte[16];
    private boolean half;
    int count;
    Rounds(byte[] key,byte[] challenge,byte[] packet)throws Exception{
        mac=Mac.getInstance("HmacSHA256");
        mac.init(new SecretKeySpec(key,"HmacSHA256"));
        mac.update(new byte[]{'T','L','7','K'});mac.update(challenge);
        byte[] derived=mac.doFinal(packet);
        try{mac.init(new SecretKeySpec(derived,"HmacSHA256"));}
        finally{Arrays.fill(derived,(byte)0);}
    }
    boolean ready(){return !half&&count>=3&&count<=7;}
    byte[] next(byte[] b){
        if(b.length!=13||b[0]!=(byte)0x80||(b[1]&255)!=(half?0xd7:0xd6)||
           count>=7||b[2]!=count+1||b[3]!=0||b[4]!=8)throw new SecurityException();
        System.arraycopy(b,5,nonce,half?8:0,8);
        half=!half;
        if(half)return sw(0x9000);
        mac.update(new byte[]{'T','L','7','R',(byte)++count});mac.update(previous);
        byte[] result=mac.doFinal(nonce);
        System.arraycopy(result,0,previous,0,16);Arrays.fill(result,(byte)0);
        return ok(previous);
    }
    private static int temp(byte[] r,int i){
        return (r[8+2*i]<<8)|(r[9+2*i]&255);
    }
    private static int total(byte[] r){return (r[5]&255)*256+(r[6]&255);}
    void checkReport(byte[] r,int cmd){
        int peak=r[4]&255,sum=total(r);
        if(r[3]!=count||peak<1||sum<peak+count-1||sum>count*peak||
           (r[7]&0xf0)!=0||(cmd!=Access.STATUS&&r[7]!=0))throw new SecurityException();
        for(int i=0;i<3;i++){
            int t=temp(r,i);
            if((r[7]&(1<<i))==0?t!=-32768:t< -400||t>850)throw new SecurityException();
        }
    }
    static String describe(byte[] r){
        StringBuilder s=new StringBuilder("\nПеревірок · ").append(r[3]).append("   Макс. · ")
            .append(r[4]&255).append(" мс   Сума · ").append(total(r)).append(" мс");
        if(r[0]==Access.STATUS&&r[1]==0){
            String[] names={"Барометр","Модуль руху","Магнітометр (оцінка)"};
            for(int i=0;i<3;i++){
                int t=temp(r,i);
                s.append('\n').append(names[i]).append(" · ");
                if(t==-32768)s.append("немає даних");
                else s.append(t<0?"−":"").append(Math.abs(t)/10).append(',').append(Math.abs(t)%10).append(" °C");
            }
            s.append("\nАЦП · ").append((r[7]&8)!=0?"є вибірка":"немає даних");
        }
        return s.toString();
    }
    void destroy(){
        mac=null;Arrays.fill(nonce,(byte)0);Arrays.fill(previous,(byte)0);
    }
}
