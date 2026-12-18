package ua.uzh.taplab;

import java.io.ByteArrayOutputStream;
import java.util.Arrays;
import javax.crypto.Cipher;
import static ua.uzh.taplab.Wire.*;

final class Echo {
    static byte[] exchange(Session s,byte[] cmd){
        byte[] b=s.run(cmd);
        if(b.length<2||b[b.length-2]!=(byte)0x90||b[b.length-1]!=0)throw new IllegalArgumentException("APDU "+hex(b));
        return Arrays.copyOf(b,b.length-2);
    }
    static byte[] simulate(Session s,byte[] boardKey,boolean damage)throws Exception{
        byte[] info=exchange(s,SELECT);
        int size=(info[1]&255)*256+(info[2]&255);
        ByteArrayOutputStream out=new ByteArrayOutputStream();
        for(int i=0;i<size;i+=STEP){
            byte[] b=exchange(s,new byte[]{(byte)128,(byte)202,(byte)(i>>8),(byte)i,(byte)Math.min(STEP,size-i)});
            out.write(b,0,b.length);
        }
        byte[] packet=out.toByteArray();
        byte[] plain=open(boardKey,packet);
        byte[] answer=reply(Cipher.ENCRYPT_MODE,boardKey,packet,plain);
        if(damage)answer[answer.length-1]^=1;
        for(int i=0;i<answer.length;i+=STEP){
            byte[] part=Arrays.copyOfRange(answer,i,Math.min(i+STEP,answer.length));
            exchange(s,join(new byte[]{(byte)128,(byte)218,(byte)(i>>8),(byte)i,(byte)part.length},part));
        }
        exchange(s,hex("80E00000"));return s.answer;
    }
}
