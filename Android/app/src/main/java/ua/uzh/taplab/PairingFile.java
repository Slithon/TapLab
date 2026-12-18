package ua.uzh.taplab;
import java.io.*;
import java.nio.charset.StandardCharsets;
final class PairingFile {
    static String read(InputStream in, byte[] buf) throws IOException {
        if(in==null||buf.length!=513)throw new IOException();
        int n=0;
        while(n<buf.length){
            int got=in.read(buf,n,buf.length-n);
            if(got<0)break;
            if(got==0)throw new IOException();
            n+=got;
        }
        if(n==0||n==buf.length)throw new IOException();
        return new String(buf,0,n,StandardCharsets.US_ASCII);
    }
}
